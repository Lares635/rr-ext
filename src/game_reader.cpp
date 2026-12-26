#include "game_reader.h"
#include <tlhelp32.h>
#include <psapi.h>
#include <cmath>
#include <cstdio>
#pragma comment(lib, "psapi.lib")
#pragma comment(lib, "advapi32.lib")

namespace {

HANDLE g_proc_handle = nullptr;

template <class T> T rd(uint64_t a) {
    T v{};
    if (!a || !g_proc_handle) return v;
    __try {
        SIZE_T n = 0;
        if (!ReadProcessMemory(g_proc_handle, (LPCVOID)a, &v, sizeof(T), &n) || n != sizeof(T))
            return T{};
    } __except (EXCEPTION_EXECUTE_HANDLER) { return T{}; }
    return v;
}

bool     plausible(uint64_t p) { return p > 0x10000 && p < 0x7FFFFFFFFFFF; }
uint64_t ptr(uint64_t a) { const uint64_t v = rd<uint64_t>(a); return plausible(v) ? v : 0; }

bool isElevated() {
    HANDLE tok = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok)) return false;
    TOKEN_ELEVATION te{};
    DWORD sz = sizeof(te);
    const bool ok = GetTokenInformation(tok, TokenElevation, &te, sizeof(te), &sz) && te.TokenIsElevated;
    CloseHandle(tok);
    return ok;
}

sim::Quat eulerToQuat(float rx, float ry, float rz) {
    const float k = 3.14159265f / 180.0f;
    const float cx = std::cos(rx * k * 0.5f), sx = std::sin(rx * k * 0.5f);
    const float cy = std::cos(ry * k * 0.5f), sy = std::sin(ry * k * 0.5f);
    const float cz = std::cos(rz * k * 0.5f), sz = std::sin(rz * k * 0.5f);
    return {cy * sx * cz + sy * cx * sz, sy * cx * cz - cy * sx * sz,
            cy * cx * sz - sy * sx * cz, cy * cx * cz + sy * sx * sz};
}

bool endsWithNoCase(const wchar_t* s, const wchar_t* suffix) {
    const size_t a = wcslen(s), b = wcslen(suffix);
    if (b > a) return false;
    return _wcsicmp(s + (a - b), suffix) == 0;
}

uint64_t moduleBaseByRegion(HANDLE proc, const wchar_t* name) {
    uint64_t addr = 0x10000;
    MEMORY_BASIC_INFORMATION mbi{};
    wchar_t path[MAX_PATH];
    while (VirtualQueryEx(proc, (LPCVOID)addr, &mbi, sizeof(mbi)) == sizeof(mbi)) {
        if (mbi.Type == MEM_IMAGE && GetMappedFileNameW(proc, mbi.BaseAddress, path, MAX_PATH)) {
            if (endsWithNoCase(path, name)) return reinterpret_cast<uint64_t>(mbi.BaseAddress);
        }
        const uint64_t next = reinterpret_cast<uint64_t>(mbi.BaseAddress) + mbi.RegionSize;
        if (next <= addr) break;
        addr = next;
        if (addr > 0x7FFFFFFFFFFF) break;
    }
    return 0;
}

uint64_t moduleBase(DWORD pid, HANDLE proc, const wchar_t* name) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
    if (snap != INVALID_HANDLE_VALUE) {
        MODULEENTRY32W me{sizeof(me)};
        uint64_t found = 0;
        for (BOOL ok = Module32FirstW(snap, &me); ok; ok = Module32NextW(snap, &me))
            if (!_wcsicmp(me.szModule, name)) { found = reinterpret_cast<uint64_t>(me.modBaseAddr); break; }
        CloseHandle(snap);
        if (found) return found;
    }

    using NtQIP = LONG (NTAPI*)(HANDLE, ULONG, PVOID, ULONG, PULONG);
    auto fn = reinterpret_cast<NtQIP>(
        GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationProcess"));
    if (fn) {
        struct PBI { PVOID r1; PVOID Peb; PVOID r2; ULONG_PTR r3; PVOID r4; } pbi{};
        if (fn(proc, 0, &pbi, sizeof(pbi), nullptr) >= 0 && pbi.Peb) {
            auto rdq = [&](uint64_t a) {
                uint64_t v = 0; SIZE_T n = 0;
                ReadProcessMemory(proc, (LPCVOID)a, &v, 8, &n);
                return v;
            };
            const uint64_t ldr = rdq(reinterpret_cast<uint64_t>(pbi.Peb) + 0x18);
            if (ldr) {
                const uint64_t head = ldr + 0x10;
                uint64_t cur = rdq(head);
                for (int i = 0; i < 512 && cur && cur != head; ++i) {
                    const uint64_t base = rdq(cur + 0x30);
                    uint16_t len = 0; SIZE_T n = 0;
                    ReadProcessMemory(proc, (LPCVOID)(cur + 0x58), &len, 2, &n);
                    const uint64_t buf = rdq(cur + 0x60);
                    const uint16_t chars = static_cast<uint16_t>(len / 2);
                    if (base && buf && chars && chars < 128) {
                        wchar_t w[128]{};
                        ReadProcessMemory(proc, (LPCVOID)buf, w, chars * 2, &n);
                        if (!_wcsicmp(w, name)) return base;
                    }
                    cur = rdq(cur);
                }
            }
        }
    }
    return moduleBaseByRegion(proc, name);
}

} // namespace

bool GameReader::attach(std::string& why) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) { why = "Snapshot fehlgeschlagen"; return false; }
    PROCESSENTRY32W pe{sizeof(pe)};
    DWORD found = 0;
    for (BOOL ok = Process32FirstW(snap, &pe); ok; ok = Process32NextW(snap, &pe))
        if (!_wcsicmp(pe.szExeFile, off::kProcessName)) { found = pe.th32ProcessID; break; }
    CloseHandle(snap);
    if (!found) { why = "ROB RUN.exe laeuft nicht"; return false; }

    HANDLE h = OpenProcess(PROCESS_VM_READ | PROCESS_QUERY_INFORMATION |
                           PROCESS_QUERY_LIMITED_INFORMATION, FALSE, found);
    const DWORD openErr = h ? 0 : GetLastError();
    if (!h) { why = "OpenProcess verweigert - als Administrator starten"; return false; }

    const uint64_t mod = moduleBase(found, h, off::kModuleName);
    if (!mod) { CloseHandle(h); why = "GameAssembly.dll nicht auffindbar"; return false; }

    g_proc_handle = h;
    process_.reset(h);
    pid_ = found; base_ = mod; frame_ = 0; misses_ = 0;

    uint8_t probe[4]{};
    SIZE_T got = 0;
    SetLastError(0);
    BOOL okRead = ReadProcessMemory(h, (LPCVOID)base_, probe, 4, &got);
    DWORD readErr = okRead ? 0 : GetLastError();

    if (!okRead && readErr == 5) {
        // Zweiter Versuch mit vollen Rechten
        detach();
        HANDLE h2 = OpenProcess(PROCESS_ALL_ACCESS, FALSE, found);
        if (h2) {
            g_proc_handle = h2;
            process_.reset(h2);
            base_ = mod;
            SetLastError(0);
            okRead = ReadProcessMemory(h2, (LPCVOID)base_, probe, 4, &got);
            readErr = okRead ? 0 : GetLastError();
            printf("DIAG zweiter Versuch mit ALL_ACCESS readOk=%d err=%lu\n", (int)okRead, readErr);
        } else {
            printf("DIAG ALL_ACCESS verweigert err=%lu\n", GetLastError());
            g_proc_handle = h;
            process_.reset(h);
            base_ = mod;
        }
    }

    MEMORY_BASIC_INFORMATION mb{};
    VirtualQueryEx(g_proc_handle, (LPCVOID)base_, &mb, sizeof(mb));
    printf("DIAG elevated=%d openErr=%lu Basis=%llX readOk=%d err=%lu protect=%lX\n",
           (int)isElevated(), openErr, (unsigned long long)base_, (int)okRead, readErr,
           (unsigned long)mb.Protect);
    printf("DIAG Welt=%llX Kamera=%llX\n",
           (unsigned long long)ptr(base_ + off::SF_WORLD_ENTITIES),
           (unsigned long long)ptr(base_ + off::SF_CAMERA));
    return true;
}

void GameReader::detach() {
    process_.reset();
    g_proc_handle = nullptr;
    pid_ = 0; base_ = 0;
}

ReadResult GameReader::read(RawFrame& out, uint32_t& retries) {
    retries = 0;
    if (!process_) return ReadResult::Lost;

    const uint64_t world = ptr(base_ + off::SF_WORLD_ENTITIES);
    const uint64_t cam   = ptr(base_ + off::SF_CAMERA);
    if (!world || !cam) {
        if (++misses_ > 200) { detach(); return ReadResult::Lost; }
        return ReadResult::Ok;
    }
    misses_ = 0;

    out.block.camera.pos = {rd<float>(cam + off::CAM_POS), rd<float>(cam + off::CAM_POS + 4),
                            rd<float>(cam + off::CAM_POS + 8)};
    out.block.camera.rot = eulerToQuat(rd<float>(cam + off::CAM_ROT),
                                       rd<float>(cam + off::CAM_ROT + 4),
                                       rd<float>(cam + off::CAM_ROT + 8));
    out.block.camera.fovY = off::CAM_FOV * 3.14159265f / 180.0f;
    out.block.frame   = ++frame_;
    out.block.magic   = sim::kMagic;
    out.block.version = sim::kVersion;

    const uint64_t list  = ptr(world + off::WORLD_BATTLE_CHARS);
    const uint64_t items = list ? ptr(list + off::LIST_ITEMS) : 0;
    const int32_t  count = list ? rd<int32_t>(list + off::LIST_SIZE) : 0;
    if (!items || count <= 0 || count > 512) return ReadResult::Ok;

    for (int32_t i = 0; i < count && out.entities.size() < off::MAX_CHARS; ++i) {
        const uint64_t ch = ptr(items + static_cast<uint64_t>(i) * 8);
        if (!ch || rd<uint8_t>(ch + off::CHAR_IS_DEAD)) continue;

        const uint64_t repl = ptr(ch + off::CHAR_REPL);
        const uint64_t pos  = repl ? ptr(repl + off::REPL_POSITION) : 0;
        if (!pos) continue;

        const sim::Vec3 p{rd<float>(pos + off::POS_X), rd<float>(pos + off::POS_Y),
                          rd<float>(pos + off::POS_Z)};
        if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z)) continue;
        if (p.x == 0.0f && p.y == 0.0f && p.z == 0.0f) continue;

        const uint64_t data   = ptr(ch + off::CHAR_DATA);
        const uint64_t common = data ? ptr(data + off::DATA_COMMON) : 0;
        const int32_t  role   = common ? rd<int32_t>(common + off::COMMON_ROLE) : 0;

        sim::Node n{};
        n.parent = -1; n.pos = p; n.rot = {0, 0, 0, 1}; n.scale = {1, 1, 1};
        snprintf(n.name, sizeof(n.name), "c%u", rd<uint32_t>(ch + off::CHAR_ID) & 0xFFFFu);

        sim::Entity e{};
        snprintf(e.name, sizeof(e.name), "c%d_r%d", i, role);
        e.firstNode = static_cast<uint32_t>(out.nodes.size());
        e.nodeCount = 1;

        out.nodes.push_back(n);
        out.entities.push_back(e);
        out.truth.push_back(p);
    }
    return ReadResult::Ok;
}
