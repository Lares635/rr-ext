// inspector.exe: zeigt die aus sim.exe gelesene Szene in einem eigenen Fenster.
//   inspector.exe                Fenster und Konsole
//   inspector.exe --check <s>    nur Konsole; Exitcode 0 = ok, 1 = Abweichung, 2 = keine Daten
#include "app_window.h"
#include "imgui.h"
#include "poller.h"
#include "settings.h"
#include "view3d.h"
#include <cstdlib>
#include <cstring>

namespace {

constexpr ImU32 kOwn   = IM_COL32(90, 210, 255, 255);
constexpr ImU32 kTruth = IM_COL32(255, 176, 60, 255);
constexpr ImU32 kBad   = IM_COL32(255, 80, 80, 255);
constexpr ImU32 kMark  = IM_COL32(255, 240, 90, 255);

view3d::View orbitView(const Settings& o, ImVec2 size) {
    using namespace view3d;
    const Vec3 fwd{std::cos(o.pitch) * std::sin(o.yaw), -std::sin(o.pitch), std::cos(o.pitch) * std::cos(o.yaw)};
    const Vec3 right = normalize(cross({0, 1, 0}, fwd));
    return {Vec3{0, 1.2f, 0} - fwd * o.distance, right, cross(fwd, right), fwd, 0.96f, {0, 0}, size};
}

view3d::View simView(const sim::Camera& c, ImVec2 size) {
    const Mat4 m = trs(c.pos, c.rot, {1, 1, 1});
    return {c.pos, column(m, 0), column(m, 1), column(m, 2), c.fovY, {0, 0}, size};
}

int runCheck(Poller& poller, double seconds) {
    Sleep(static_cast<DWORD>(seconds * 1000));
    const Snapshot s = poller.snapshot();
    poller.stop();
    if (!s.connected || s.polls == 0) { printf("ERGEBNIS: keine Daten (%s)\n", s.status.c_str()); return 2; }
    printf("ERGEBNIS: %s, %llu Polls, max. Abweichung %.4f mm, fehlerhafte Polls %llu\n",
           s.failedPolls ? "FEHLER" : "ok", s.polls, s.maxTotal * 1000, s.failedPolls);
    return s.failedPolls ? 1 : 0;
}

const char* entityOf(const Snapshot& s, int node) {
    for (const sim::Entity& e : s.raw.entities)
        if (static_cast<uint32_t>(node) - e.firstNode < e.nodeCount) return e.name;
    return "?";
}

void highlight(const view3d::View& view, ImDrawList* dl, const Snapshot& s, int node) {
    const sim::Vec3 v = view.toView(s.world[node]);
    if (v.z < view3d::View::kNear) return;
    const ImVec2 p    = view.toScreen(v);
    const float  size = ImGui::GetFontSize();
    char text[64];
    snprintf(text, sizeof(text), "%s / %s", entityOf(s, node), s.raw.nodes[node].name);
    dl->AddCircle(p, size * 0.6f, kMark, 0, 2.5f);
    const ImVec2 at{p.x + size, p.y - size * 1.8f};
    dl->AddText(ImGui::GetFont(), size * 1.7f, {at.x + 1.5f, at.y + 1.5f}, IM_COL32(0, 0, 0, 255), text);
    dl->AddText(ImGui::GetFont(), size * 1.7f, at, kMark, text);
}

struct Tree {
    const Snapshot&               s;
    float                         limit;
    bool                          jump;       // Auswahl aufklappen und in Sicht rollen
    std::vector<std::vector<int>> children;
    std::vector<char>             ancestor;   // Vorfahren der Auswahl
};

void drawNode(const Tree& t, int i, int& selected) {
    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_DefaultOpen |
                               ImGuiTreeNodeFlags_SpanAvailWidth;
    if (t.children[i].empty()) flags |= ImGuiTreeNodeFlags_Leaf;
    if (i == selected) flags |= ImGuiTreeNodeFlags_Selected;
    if (t.jump && t.ancestor[i]) ImGui::SetNextItemOpen(true);
    const bool bad = t.s.deviation[i] > t.limit;
    if (bad) ImGui::PushStyleColor(ImGuiCol_Text, kBad);
    const bool open = ImGui::TreeNodeEx(reinterpret_cast<void*>(static_cast<intptr_t>(i + 1)), flags, "%s",
                                        t.s.raw.nodes[i].name);
    if (bad) ImGui::PopStyleColor();
    if (t.jump && i == selected) ImGui::SetScrollHereY();
    if (ImGui::IsItemClicked()) selected = i;
    if (open) {
        for (int c : t.children[i]) drawNode(t, c, selected);
        ImGui::TreePop();
    }
}

} // namespace

int main(int argc, char** argv) {
    SetConsoleOutputCP(CP_UTF8);
    HANDLE err = GetStdHandle(STD_ERROR_HANDLE);
    DWORD  mode = 0;
    if (GetConsoleMode(err, &mode)) SetConsoleMode(err, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);

    Poller poller;
    poller.start();
    if (argc >= 2 && std::strcmp(argv[1], "--check") == 0)
        return runCheck(poller, argc >= 3 ? std::atof(argv[2]) : 5.0);

    AppWindow window;
    if (!window.create(L"Inspector", 1280, 800)) { window.destroy(); poller.stop(); return 1; }

    Settings cfg;
    loadSettings(cfg);
    poller.setThreshold(cfg.thresholdCm / 100);
    int    selected = -1;          // -1 = kein Knoten
    ImGuiTextFilter search;
    bool   saved = false;
    double noticeUntil = 0;

    while (window.pump()) {
        const Snapshot s = poller.snapshot();
        window.beginFrame();
        const ImGuiIO& io = ImGui::GetIO();
        if (!io.WantCaptureMouse) {
            if (ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0)) {
                cfg.yaw = std::remainder(cfg.yaw + io.MouseDelta.x * 0.006f, 6.2831853f);
                cfg.pitch = std::clamp(cfg.pitch + io.MouseDelta.y * 0.006f, -0.2f, 1.5f);
            }
            cfg.distance = std::clamp(cfg.distance * (1.0f - 0.1f * io.MouseWheel), 2.0f, 40.0f);
        }

        const bool haveData = s.connected && !s.world.empty();
        const float limit   = poller.threshold();
        if (haveData && selected >= static_cast<int>(s.world.size())) selected = -1;
        const view3d::View view = cfg.simCamera && haveData ? simView(s.raw.block.camera, io.DisplaySize)
                                                           : orbitView(cfg, io.DisplaySize);
        ImDrawList* dl = ImGui::GetBackgroundDrawList();
        view.grid(dl, 6, IM_COL32(70, 78, 90, 255));
        if (haveData)
            for (const sim::Entity& e : s.raw.entities) {
                if (e.nodeCount == 0 || e.firstNode + e.nodeCount > s.world.size()) continue;
                for (uint32_t i = e.firstNode; cfg.skeleton && i < e.firstNode + e.nodeCount; ++i) {
                    const int  parent = s.raw.nodes[i].parent;
                    const bool bad    = s.deviation[i] > limit;
                    if (parent >= 0) view.line(dl, s.world[parent], s.world[i], kOwn, 2.0f);
                    view.dotAt(dl, s.world[i], bad ? kBad : kOwn, bad ? 6.0f : 2.5f);
                }
                const view3d::Aabb b = view3d::bounds(&s.world[e.firstNode], e.nodeCount, 0.12f);
                // Echte Box breit darunter, eigene schmal darüber: deckungsgleich heißt richtig gerechnet.
                if (cfg.truthBoxes) view.box(dl, view3d::bounds(&s.raw.truth[e.firstNode], e.nodeCount, 0.12f), kTruth, 4.0f);
                if (cfg.boxes) view.box(dl, b, kOwn, 1.5f);
                if (cfg.names) view.label(dl, {b.lo.x, b.hi.y + 0.1f, b.lo.z}, kOwn, e.name);
            }

        if (haveData && selected >= 0) highlight(view, dl, s, selected);

        const float unit = ImGui::GetFontSize();
        ImGui::SetNextWindowPos({12, 12}, ImGuiCond_FirstUseEver);
        ImGui::Begin("Inspector", nullptr, ImGuiWindowFlags_AlwaysAutoResize);
        if (s.connected) ImGui::Text("Verbunden, PID %lu, Bild %u", s.pid, s.raw.block.frame);
        else             ImGui::TextUnformatted(s.status.c_str());
        ImGui::Text("%.0f Polls/s, Wiederholungen %llu, verworfen %llu", s.pollsPerSecond, s.retries, s.torn);

        ImGui::SeparatorText("Kreuzvergleich");
        if (haveData) {
            const bool bad = s.maxNow > limit;
            ImGui::PushStyleColor(ImGuiCol_Text, bad ? kBad : IM_COL32(120, 230, 140, 255));
            ImGui::TextUnformatted(bad ? "FEHLER: Abweichung über der Schwelle" : "In Ordnung");
            ImGui::PopStyleColor();
            ImGui::Text("Max. jetzt: %.4f mm (%.20s)", s.maxNow * 1000,
                        s.maxNode >= 0 ? s.raw.nodes[s.maxNode].name : "-");
            ImGui::Text("Max. gesamt: %.4f mm", s.maxTotal * 1000);
            ImGui::Text("Fehlerhafte Polls: %llu von %llu", s.failedPolls, s.polls);
        } else {
            ImGui::TextDisabled("keine Daten");
        }
        ImGui::SetNextItemWidth(unit * 10);
        if (ImGui::SliderFloat("Schwelle", &cfg.thresholdCm, 0.1f, 20.0f, "%.1f cm", ImGuiSliderFlags_AlwaysClamp))
            poller.setThreshold(cfg.thresholdCm / 100);
        if (ImGui::Button("Zähler zurücksetzen")) poller.resetStats();

        ImGui::SeparatorText("Ansicht");
        ImGui::Checkbox("Kamera der Simulation", &cfg.simCamera);
        ImGui::Checkbox("Berechnete Boxen", &cfg.boxes);
        ImGui::Checkbox("Echte Boxen aus sim.exe", &cfg.truthBoxes);
        ImGui::Checkbox("Skelett", &cfg.skeleton);
        ImGui::Checkbox("Namen", &cfg.names);
        ImGui::TextDisabled("Ziehen dreht, Mausrad zoomt");
        if (ImGui::Button("Einstellungen speichern")) {
            saved = saveSettings(cfg);
            noticeUntil = ImGui::GetTime() + 3.0;
        }
        if (ImGui::GetTime() < noticeUntil) {
            ImGui::SameLine();
            ImGui::TextUnformatted(saved ? "gespeichert" : "Speichern fehlgeschlagen");
        }
        ImGui::End();

        ImGui::SetNextWindowPos({io.DisplaySize.x - unit * 21, 12}, ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSize({unit * 20, io.DisplaySize.y - 24}, ImGuiCond_FirstUseEver);
        ImGui::Begin("Hierarchie");
        if (haveData) {
            if (selected >= 0) {
                const sim::Node& n = s.raw.nodes[selected];
                const sim::Vec3  w = s.world[selected], t = s.raw.truth[selected];
                ImGui::Text("Knoten %d: %s / %s", selected, entityOf(s, selected), n.name);
                ImGui::Text("Position  %.3f  %.3f  %.3f", n.pos.x, n.pos.y, n.pos.z);
                ImGui::Text("Rotation  %.3f  %.3f  %.3f  %.3f", n.rot.x, n.rot.y, n.rot.z, n.rot.w);
                ImGui::Text("Skalierung  %.3f  %.3f  %.3f", n.scale.x, n.scale.y, n.scale.z);
                ImGui::Text("Welt berechnet  %.3f  %.3f  %.3f", w.x, w.y, w.z);
                ImGui::Text("Welt sim.exe  %.3f  %.3f  %.3f", t.x, t.y, t.z);
                ImGui::Text("Abweichung  %.4f mm", s.deviation[selected] * 1000);
            } else {
                ImGui::TextDisabled("Knoten anklicken oder suchen");
            }
            ImGui::Separator();

            const int count = static_cast<int>(s.world.size());
            bool jump = false;
            search.Draw("Suchen", unit * 13);
            if (search.IsActive()) {
                ImGui::BeginChild("treffer", {0, unit * 8}, ImGuiChildFlags_Borders);
                for (int i = 0; i < count; ++i) {
                    if (!search.PassFilter(s.raw.nodes[i].name)) continue;
                    char label[80];
                    snprintf(label, sizeof(label), "%s / %s##%d", entityOf(s, i), s.raw.nodes[i].name, i);
                    if (ImGui::Selectable(label, i == selected)) { selected = i; jump = true; }
                }
                ImGui::EndChild();
            }

            Tree tree{s, limit, jump, std::vector<std::vector<int>>(count), std::vector<char>(count)};
            for (int i = 0; i < count; ++i)
                if (s.raw.nodes[i].parent >= 0) tree.children[s.raw.nodes[i].parent].push_back(i);
            for (int i = selected; i >= 0; i = s.raw.nodes[i].parent) tree.ancestor[i] = i != selected;
            ImGui::BeginChild("baum");
            for (const sim::Entity& e : s.raw.entities) {
                if (jump && entityOf(s, selected) == e.name) ImGui::SetNextItemOpen(true);
                if (!ImGui::CollapsingHeader(e.name, ImGuiTreeNodeFlags_DefaultOpen)) continue;
                for (uint32_t i = e.firstNode; i < e.firstNode + e.nodeCount; ++i)
                    if (s.raw.nodes[i].parent < 0) drawNode(tree, static_cast<int>(i), selected);
            }
            ImGui::EndChild();
        }
        ImGui::End();
        window.endFrame(0.07f, 0.08f, 0.10f);
    }
    window.destroy();
    poller.stop();
    return 0;
}
