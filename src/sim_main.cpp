// sim.exe: simuliert die Szene, zeichnet sie selbst und veröffentlicht sie im Block ".simblk".
#include "app_window.h"
#include "imgui.h"
#include "scene.h"
#include "view3d.h"
#include <DirectXMath.h>
#include <chrono>
#include <cstring>
#include <cwchar>

#pragma section(".simblk", read, write)
__declspec(allocate(".simblk")) sim::Block g_block = {sim::kMagic, sim::kVersion};

namespace {

constexpr float kFaultOffset = 0.10f;   // Meter

// Veröffentlichte Kopie. Größe bleibt nach dem Start fest, damit die Zeiger gültig bleiben.
struct Published {
    std::vector<sim::Entity> entities;
    std::vector<sim::Node>   nodes;
    std::vector<sim::Vec3>   truth;
};

void publish(Published& out, const Scene& scene, bool fault) {
    InterlockedIncrement(reinterpret_cast<volatile LONG*>(&g_block.seq));      // ungerade: wird geschrieben
    std::memcpy(out.entities.data(), scene.entities().data(), out.entities.size() * sizeof(sim::Entity));
    std::memcpy(out.nodes.data(), scene.nodes().data(), out.nodes.size() * sizeof(sim::Node));
    std::memcpy(out.truth.data(), scene.world().data(), out.truth.size() * sizeof(sim::Vec3));
    if (fault) out.truth[scene.entities()[0].firstNode + 5].x += kFaultOffset;
    g_block.camera      = scene.camera();
    g_block.entityCount = static_cast<uint32_t>(out.entities.size());
    g_block.nodeCount   = static_cast<uint32_t>(out.nodes.size());
    g_block.entities    = reinterpret_cast<uint64_t>(out.entities.data());
    g_block.nodes       = reinterpret_cast<uint64_t>(out.nodes.data());
    g_block.truth       = reinterpret_cast<uint64_t>(out.truth.data());
    g_block.frame++;
    InterlockedIncrement(reinterpret_cast<volatile LONG*>(&g_block.seq));      // gerade: fertig
}

// Muss vor der Freigabe der veröffentlichten Daten laufen: Ohne Kennung bricht der Leser ab,
// statt freigegebenen Speicher mit noch gültiger Sequenznummer auszuwerten.
void unpublish() {
    InterlockedIncrement(reinterpret_cast<volatile LONG*>(&g_block.seq));
    InterlockedExchange(reinterpret_cast<volatile LONG*>(&g_block.magic), 0);
    InterlockedIncrement(reinterpret_cast<volatile LONG*>(&g_block.seq));
}

view3d::View viewFrom(const sim::Camera& c, ImVec2 size) {
    using namespace DirectX;
    const XMVECTOR q = XMVectorSet(c.rot.x, c.rot.y, c.rot.z, c.rot.w);
    auto axis = [&](float x, float y, float z) {
        XMFLOAT3 f;
        XMStoreFloat3(&f, XMVector3Rotate(XMVectorSet(x, y, z, 0), q));
        return sim::Vec3{f.x, f.y, f.z};
    };
    return {c.pos, axis(1, 0, 0), axis(0, 1, 0), axis(0, 0, 1), c.fovY, {0, 0}, size};
}

} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR cmdLine, int) {
    Scene     scene;
    Published out{scene.entities(), scene.nodes(), scene.world()};
    if (out.nodes.size() > sim::kMaxNodes || out.entities.size() > sim::kMaxEntities) return 1;

    AppWindow window;
    if (!window.create(L"Simulation", 960, 680)) { window.destroy(); return 1; }

    bool  paused = false, cameraMoves = true, boxes = true, skeleton = true;
    bool  fault  = std::wcsstr(cmdLine, L"--fault") != nullptr;
    float speed = 1.0f, t = 0.0f, cameraTime = 0.0f;
    auto  last = std::chrono::steady_clock::now();

    while (window.pump()) {
        const auto  now = std::chrono::steady_clock::now();
        const float dt  = std::min(std::chrono::duration<float>(now - last).count(), 0.1f);
        last = now;
        if (!paused) t += dt * speed;
        if (cameraMoves) cameraTime += dt;
        scene.update(t, cameraTime);
        publish(out, scene, fault);

        window.beginFrame();
        const view3d::View view = viewFrom(scene.camera(), ImGui::GetIO().DisplaySize);
        ImDrawList* dl = ImGui::GetBackgroundDrawList();
        view.grid(dl, 6, IM_COL32(70, 78, 90, 255));
        for (const sim::Entity& e : out.entities) {
            const sim::Vec3* p = out.truth.data() + e.firstNode;
            if (skeleton)
                for (uint32_t i = 0; i < e.nodeCount; ++i) {
                    const int parent = out.nodes[e.firstNode + i].parent;
                    if (parent >= 0) view.line(dl, out.truth[parent], p[i], IM_COL32(230, 230, 235, 255), 2.0f);
                    view.dotAt(dl, p[i], IM_COL32(230, 230, 235, 255), 2.5f);
                }
            const view3d::Aabb b = view3d::bounds(p, e.nodeCount, 0.12f);
            if (boxes) view.box(dl, b, IM_COL32(255, 176, 60, 255), 1.5f);
            view.label(dl, {b.lo.x, b.hi.y + 0.1f, b.lo.z}, IM_COL32(255, 210, 140, 255), e.name);
        }

        ImGui::SetNextWindowPos({12, 12}, ImGuiCond_FirstUseEver);
        ImGui::Begin("Simulation", nullptr, ImGuiWindowFlags_AlwaysAutoResize);
        ImGui::Checkbox("Pause", &paused);
        ImGui::SliderFloat("Tempo", &speed, 0.0f, 3.0f, "%.1fx");
        ImGui::Checkbox("Kamera bewegen", &cameraMoves);
        ImGui::Checkbox("Echte Boxen zeichnen", &boxes);
        ImGui::Checkbox("Skelett zeichnen", &skeleton);
        ImGui::Separator();
        ImGui::Checkbox("Fehler einspeisen (Kopf Läufer A, 10 cm)", &fault);
        ImGui::Text("Bild %u, %u Knoten", g_block.frame, g_block.nodeCount);
        ImGui::End();
        window.endFrame(0.09f, 0.10f, 0.12f);
    }
    unpublish();
    window.destroy();
    return 0;
}
