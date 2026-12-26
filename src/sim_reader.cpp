#include "sim_reader.h"
#include "exe_path.h"
#include <tlhelp32.h>
#include <chrono>
#include <cstddef>
#include <cstring>
#include <utility>

namespace {

// Zeitgrenze je Abfrage. Schreiben dauert in sim.exe meist unter 1 µs. Wird sie dabei vom
// Prozessor verdrängt, bleibt seq aber deutlich länger ungerade.
constexpr auto kReadBudget = std::chrono::milliseconds(2);

// Gültiger Adressbereich eines 64-Bit-Prozesses und größter Block, den ein Zugriff braucht.
constexpr uint64_t kMinAddress = 0x10000;
constexpr uint64_t kMaxAddress = 0x7FFFFFFFFFFF;
constexpr size_t   kMaxRead    = sizeof(sim::Node) * sim::kMaxNodes;
constexpr WORD     kMaxSections = 96;

// Eigene Funktion, weil __try im selben Rahmen keine Objekte mit Destruktor zulässt.
bool guardedRead(HANDLE process, uint64_t address, void* dst, size_t size) {
    SIZE_T got = 0;
    __try {
        return ReadProcessMemory(process, reinterpret_cast<const void*>(address), dst, size, &got) && got == size;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION || GetExceptionCode() == EXCEPTION_IN_PAGE_ERROR
                    ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return false;
    }
}

UniqueHandle snapshot(DWORD flags, DWORD pid) {
    const HANDLE h = CreateToolhelp32Snapshot(flags, pid);
    return UniqueHandle(h == INVALID_HANDLE_VALUE ? nullptr : h);
}

uint64_t moduleBase(DWORD pid) {
    UniqueHandle snap;
    for (int i = 0; i < 10; ++i) {      // ERROR_BAD_LENGTH: Modulliste änderte sich gerade
        snap = snapshot(TH32CS_SNAPMODULE, pid);
        if (snap || GetLastError() != ERROR_BAD_LENGTH) break;
    }
    if (!snap) return 0;
    MODULEENTRY32W me{};
    me.dwSize = sizeof(me);
    for (BOOL ok = Module32FirstW(snap.get(), &me); ok; ok = Module32NextW(snap.get(), &me))
        if (_wcsicmp(me.szModule, sim::kProcessName) == 0) return reinterpret_cast<uint64_t>(me.modBaseAddr);
    return 0;
}

// Namen sicher abschließen und Knotenbereiche der Entities prüfen, bevor jemand damit indiziert.
bool sanitize(RawFrame& f) {
    for (sim::Node& n : f.nodes) n.name[sizeof(n.name) - 1] = '\0';
    for (sim::Entity& e : f.entities) {
        e.name[sizeof(e.name) - 1] = '\0';
        if (e.firstNode > f.nodes.size() || e.nodeCount > f.nodes.size() - e.firstNode) return false;
    }
    return true;
}

} // namespace

bool SimReader::attach(std::string& why) {
    detach();
    why = "sim.exe läuft nicht";
    const std::wstring wanted = besideExe(sim::kProcessName);

    const UniqueHandle snap = snapshot(TH32CS_SNAPPROCESS, 0);
    if (!snap) { why = "Prozessliste nicht lesbar"; return false; }
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    for (BOOL ok = Process32FirstW(snap.get(), &pe); ok && !process_; ok = Process32NextW(snap.get(), &pe)) {
        if (_wcsicmp(pe.szExeFile, sim::kProcessName) != 0) continue;
        UniqueHandle h(OpenProcess(PROCESS_VM_READ | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pe.th32ProcessID));
        if (!h) { why = "sim.exe lässt sich nicht öffnen"; continue; }
        wchar_t path[MAX_PATH * 4];
        DWORD len = static_cast<DWORD>(std::size(path));
        if (!QueryFullProcessImageNameW(h.get(), 0, path, &len) || _wcsicmp(path, wanted.c_str()) != 0) {
            why = "gefundene sim.exe stammt aus einem anderen Ordner";
            continue;
        }
        process_ = std::move(h);
        pid_     = pe.th32ProcessID;
    }
    if (!process_) return false;

    const uint64_t base = moduleBase(pid_);
    block_ = base ? findBlock(base) : 0;
    sim::Block b{};
    if (!block_ || !readBytes(block_, &b, sizeof(b))) {
        why = "Block .simblk nicht gefunden";
        detach();
        return false;
    }
    if (b.magic != sim::kMagic || b.version != sim::kVersion) {
        why = "Kennung oder Version des Blocks passt nicht";
        detach();
        return false;
    }
    why.clear();
    return true;
}

void SimReader::detach() {
    process_.reset();
    pid_   = 0;
    block_ = 0;
}

bool SimReader::readBytes(uint64_t address, void* dst, size_t size) const {
    if (!process_ || size == 0 || size > kMaxRead) return false;
    if (address < kMinAddress || address > kMaxAddress - size) return false;
    return guardedRead(process_.get(), address, dst, size);
}

// Sucht die Sektion ".simblk" in den PE-Headern des geladenen Moduls.
uint64_t SimReader::findBlock(uint64_t base) const {
    IMAGE_DOS_HEADER dos{};
    IMAGE_NT_HEADERS64 nt{};
    if (!readBytes(base, &dos, sizeof(dos)) || dos.e_magic != IMAGE_DOS_SIGNATURE ||
        dos.e_lfanew <= 0) return 0;
    const uint64_t ntAddr = base + dos.e_lfanew;
    if (!readBytes(ntAddr, &nt, sizeof(nt)) || nt.Signature != IMAGE_NT_SIGNATURE ||
        nt.FileHeader.NumberOfSections > kMaxSections) return 0;
    const uint64_t first = ntAddr + offsetof(IMAGE_NT_HEADERS64, OptionalHeader) + nt.FileHeader.SizeOfOptionalHeader;
    for (WORD i = 0; i < nt.FileHeader.NumberOfSections; ++i) {
        IMAGE_SECTION_HEADER s{};
        if (!readBytes(first + i * sizeof(s), &s, sizeof(s))) return 0;
        if (std::strncmp(reinterpret_cast<const char*>(s.Name), sim::kSectionName, sizeof(s.Name)) == 0)
            return s.Misc.VirtualSize >= sizeof(sim::Block) ? base + s.VirtualAddress : 0;
    }
    return 0;
}

ReadResult SimReader::read(RawFrame& out, uint32_t& retries) {
    const auto deadline = std::chrono::steady_clock::now() + kReadBudget;
    for (retries = 0;; ++retries) {
        if (retries) {
            if (std::chrono::steady_clock::now() >= deadline) return ReadResult::Torn;
            SwitchToThread();
        }
        sim::Block& b = out.block;
        if (!readBytes(block_, &b, sizeof(b)) || b.magic != sim::kMagic) return ReadResult::Lost;
        if (b.seq & 1) continue;
        if (b.entityCount > sim::kMaxEntities || b.nodeCount > sim::kMaxNodes) return ReadResult::Lost;
        if (!readArray(b.entities, out.entities, b.entityCount) ||
            !readArray(b.nodes, out.nodes, b.nodeCount) ||
            !readArray(b.truth, out.truth, b.nodeCount)) return ReadResult::Lost;
        uint32_t seqAfter = 0;
        if (!readBytes(block_ + offsetof(sim::Block, seq), &seqAfter, sizeof(seqAfter))) return ReadResult::Lost;
        if (seqAfter == b.seq) return sanitize(out) ? ReadResult::Ok : ReadResult::Lost;
    }
}
