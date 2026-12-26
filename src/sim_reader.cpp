#include "sim_reader.h"
#include <tlhelp32.h>
#include <chrono>
#include <cstddef>
#include <cstring>

namespace {

// Zeitgrenze je Abfrage. Schreiben dauert in sim.exe meist unter 1 µs. Wird sie dabei vom
// Prozessor verdrängt, bleibt seq aber deutlich länger ungerade.
constexpr auto kReadBudget = std::chrono::milliseconds(2);

std::wstring expectedPath() {
    wchar_t buf[MAX_PATH * 4];
    const DWORD n = GetModuleFileNameW(nullptr, buf, static_cast<DWORD>(std::size(buf)));
    std::wstring path(buf, n);
    path.erase(path.find_last_of(L'\\') + 1);
    return path + sim::kProcessName;
}

uint64_t moduleBase(DWORD pid) {
    HANDLE snap = INVALID_HANDLE_VALUE;
    for (int i = 0; i < 10; ++i) {      // ERROR_BAD_LENGTH: Modulliste änderte sich gerade
        snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, pid);
        if (snap != INVALID_HANDLE_VALUE || GetLastError() != ERROR_BAD_LENGTH) break;
    }
    if (snap == INVALID_HANDLE_VALUE) return 0;
    uint64_t base = 0;
    MODULEENTRY32W me{};
    me.dwSize = sizeof(me);
    for (BOOL ok = Module32FirstW(snap, &me); ok; ok = Module32NextW(snap, &me))
        if (_wcsicmp(me.szModule, sim::kProcessName) == 0) {
            base = reinterpret_cast<uint64_t>(me.modBaseAddr);
            break;
        }
    CloseHandle(snap);
    return base;
}

} // namespace

bool SimReader::attach(std::string& why) {
    detach();
    why = "sim.exe läuft nicht";
    const std::wstring wanted = expectedPath();

    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) { why = "Prozessliste nicht lesbar"; return false; }
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    for (BOOL ok = Process32FirstW(snap, &pe); ok && !process_; ok = Process32NextW(snap, &pe)) {
        if (_wcsicmp(pe.szExeFile, sim::kProcessName) != 0) continue;
        HANDLE h = OpenProcess(PROCESS_VM_READ | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pe.th32ProcessID);
        if (!h) { why = "sim.exe lässt sich nicht öffnen"; continue; }
        wchar_t path[MAX_PATH * 4];
        DWORD len = static_cast<DWORD>(std::size(path));
        if (!QueryFullProcessImageNameW(h, 0, path, &len) || _wcsicmp(path, wanted.c_str()) != 0) {
            why = "gefundene sim.exe stammt aus einem anderen Ordner";
            CloseHandle(h);
            continue;
        }
        process_ = h;
        pid_     = pe.th32ProcessID;
    }
    CloseHandle(snap);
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
    if (process_) CloseHandle(process_);
    process_ = nullptr;
    pid_     = 0;
    block_   = 0;
}

bool SimReader::readBytes(uint64_t address, void* dst, size_t size) const {
    SIZE_T got = 0;
    return process_ && address &&
           ReadProcessMemory(process_, reinterpret_cast<const void*>(address), dst, size, &got) && got == size;
}

// Sucht die Sektion ".simblk" in den PE-Headern des geladenen Moduls.
uint64_t SimReader::findBlock(uint64_t base) const {
    IMAGE_DOS_HEADER dos{};
    IMAGE_NT_HEADERS64 nt{};
    if (!readBytes(base, &dos, sizeof(dos)) || dos.e_magic != IMAGE_DOS_SIGNATURE) return 0;
    const uint64_t ntAddr = base + dos.e_lfanew;
    if (!readBytes(ntAddr, &nt, sizeof(nt)) || nt.Signature != IMAGE_NT_SIGNATURE) return 0;
    const uint64_t first = ntAddr + offsetof(IMAGE_NT_HEADERS64, OptionalHeader) + nt.FileHeader.SizeOfOptionalHeader;
    for (WORD i = 0; i < nt.FileHeader.NumberOfSections; ++i) {
        IMAGE_SECTION_HEADER s{};
        if (!readBytes(first + i * sizeof(s), &s, sizeof(s))) return 0;
        if (std::strncmp(reinterpret_cast<const char*>(s.Name), sim::kSectionName, sizeof(s.Name)) == 0)
            return base + s.VirtualAddress;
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
        if (seqAfter == b.seq) return ReadResult::Ok;
    }
}
