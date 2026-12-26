#include "game_reader.h"
#include <tlhelp32.h>
#include <cmath>
#include <cstdio>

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

sim::Quat eulerToQuat(float rx, float ry, float rz) {
    const float k = 3.14159265f / 180.0f;
    const float cx = std::cos(rx * k * 0.5f), sx = std::sin(rx * k * 0.5f);
    const float cy = std::cos(ry * k * 0.5f), sy = std::sin(ry * k * 0.5f);
    const float cz = std::cos(rz * k * 0.5f), sz = std::sin(rz * k * 0.5f);
    return {cy * sx * cz + sy * cx * sz, sy * cx * cz - cy * sx * sz,
            cy * cx * sz - sy * sx * cz, cy * cx * cz + sy * sx * sz};
}

uint64_t moduleBase(DWORD pid, const wchar_t* name) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
    if (snap == INVALID_HANDLE_VALUE) return 0;
    MODULEENTRY32W me{sizeof(me)};
    uint64_t found = 0;
    for (BOOL ok = Module32FirstW(snap, &me); ok; ok = Module32NextW(snap, &me))
        if (!_wcsicmp(me.szModule, name)) { found = reinterpret_cast<uint64_t>(me.modBaseAddr); break; }
    CloseHandle(snap);
    return found;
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
    if (!found) { why = "RobRun.exe laeuft nicht"; return false; }

    HANDLE h = OpenProcess(PROCESS_VM_READ | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, found);
    if (!h) { why = "OpenProcess verweigert - als Administrator starten"; return false; }

    const uint64_t mod = moduleBase(found, off::kModuleName);
    if (!mod) { CloseHandle(h); why = "GameAssembly.dll nicht gefunden"; return false; }

    g_proc_handle = h;
    process_.reset(h);
    pid_ = found; base_ = mod; frame_ = 0; misses_ = 0;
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
