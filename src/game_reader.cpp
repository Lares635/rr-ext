#include "game_reader.h"
#include <tlhelp32.h>
#include <psapi.h>
#include <winioctl.h>
#include <cmath>
#include <cstdio>
#pragma comment(lib, "psapi.lib")
#pragma comment(lib, "advapi32.lib")

namespace {

#define RRKM_IOCTL_READ CTL_CODE(FILE_DEVICE_UNKNOWN, 0x800, METHOD_BUFFERED, FILE_ANY_ACCESS)

HANDLE   g_proc_handle = nullptr;
DWORD    g_pid_v       = 0;
HANDLE   g_dev         = nullptr;

HANDLE device() {
    if (g_dev) return g_dev == INVALID_HANDLE_VALUE ? nullptr : g_dev;
    g_dev = CreateFileW(L"\\\\?\\GLOBALROOT\\Device\\rrkm", GENERIC_READ | GENERIC_WRITE,
                        FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    return g_dev == INVALID_HANDLE_VALUE ? nullptr : g_dev;
}

bool readRaw(uint64_t addr, void* dst, size_t n) {
    if (!addr || !n || n > 0x1000) return false;

    if (HANDLE d = device()) {
        struct Req { uint32_t pid; uint32_t size; uint64_t address; } in{g_pid_v, (uint32_t)n, addr};
        uint8_t out[sizeof(Req) + 0x1000];
        DWORD ret = 0;
        if (!DeviceIoControl(d, RRKM_IOCTL_READ, &in, sizeof(in), out,
                             (DWORD)(sizeof(Req) + n), &ret, nullptr))
            return false;
        if (ret < sizeof(Req) + n) return false;
        memcpy(dst, out + sizeof(Req), n);
        return true;
    }

    if (!g_proc_handle) return false;
    SIZE_T got = 0;
    return ReadProcessMemory(g_proc_handle, (LPCVOID)addr, dst, n, &got) && got == n;
}

template <class T> T rd(uint64_t a) {
    T v{};
    readRaw(a, &v, sizeof(T));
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

    printf("DIAG elevated=%d\n", (int)isElevated());

    HANDLE hq = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, found);
    if (!hq) { why = "OpenProcess (Query) verweigert"; return false; }
    const uint64_t mod = moduleBaseByRegion(hq, off::kModuleName);
    CloseHandle(hq);
    if (!mod) { why = "GameAssembly.dll nicht auffindbar"; return false; }

    pid_ = found;
    base_ = mod;
    frame_ = 0;
    misses_ = 0;
    g_pid_v = found;

    uint8_t probe[4]{};
    if (device()) {
        printf("DIAG Treiber gefunden, Basis=%llX\n", (unsigned long long)base_);
        if (!readRaw(base_, probe, 4)) { why = "Treiberlesen fehlgeschlagen"; return false; }
        g_proc_handle = nullptr;
        printf("DIAG Treiberlesen ok, MZ=%02X%02X\n", probe[0], probe[1]);
    } else {
        HANDLE h = OpenProcess(PROCESS_VM_READ | PROCESS_QUERY_INFORMATION, FALSE, found);
        if (!h) { why = "kein Treiber und kein Lese-Handle"; return false; }
        g_proc_handle = h;
        if (!readRaw(base_, probe, 4)) {
            CloseHandle(h); g_proc_handle = nullptr;
            why = "RPM verweigert - Treiber laden";
            return false;
        }
        printf("DIAG RPM ok, Basis=%llX\n", (unsigned long long)base_);
    }

    printf("DIAG Welt=%llX Kamera=%llX\n",
           (unsigned long long)ptr(base_ + off::SF_WORLD_ENTITIES),
           (unsigned long long)ptr(base_ + off::SF_CAMERA));
    return true;
}

void GameReader::detach() {
    if (g_proc_handle) { CloseHandle(g_proc_handle); g_proc_handle = nullptr; }
    pid_ = 0; base_ = 0;
}

ReadResult GameReader::read(RawFrame& out, uint32_t& retries) {
    retries = 0;
    if (!pid_) return ReadResult::Lost;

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
