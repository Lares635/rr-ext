#include "scene.h"
#include <windows.h>
#include <DirectXMath.h>
#include <cmath>
#include <cstdio>

using namespace DirectX;

namespace {
sim::Quat euler(float pitch, float yaw, float roll) {
    XMFLOAT4 q;
    XMStoreFloat4(&q, XMQuaternionRotationRollPitchYaw(pitch, yaw, roll));
    return {q.x, q.y, q.z, q.w};
}
} // namespace

int Scene::add(const char* name, int parent, sim::Vec3 pos, sim::Vec3 scale) {
    sim::Node n{};
    snprintf(n.name, sizeof(n.name), "%s", name);
    n.parent = parent;
    n.pos    = pos;
    n.rot    = {0, 0, 0, 1};
    n.scale  = scale;
    nodes_.push_back(n);
    return static_cast<int>(nodes_.size()) - 1;
}

void Scene::beginEntity(const char* name) {
    sim::Entity e{};
    snprintf(e.name, sizeof(e.name), "%s", name);
    e.firstNode = static_cast<uint32_t>(nodes_.size());
    entities_.push_back(e);
}

void Scene::endEntity() {
    entities_.back().nodeCount = static_cast<uint32_t>(nodes_.size()) - entities_.back().firstNode;
}

Scene::Walker Scene::addWalker(const char* name, float radius, float speed, float phase, float size) {
    Walker w{};
    w.radius = radius; w.speed = speed; w.phase = phase;
    beginEntity(name);
    w.root  = add("root", -1, {0, 0, 0}, {size, size, size});
    w.hips  = add("hips", w.root, {0, 0.95f, 0});
    w.spine = add("spine", w.hips, {0, 0.20f, 0});
    // Ungleichmäßige Skalierung mitten in der Kette: erzeugt Scherung bei gedrehten Kindern.
    w.chest = add("chest", w.spine, {0, 0.25f, 0}, {1.15f, 1.0f, 0.85f});
    w.neck  = add("neck", w.chest, {0, 0.25f, 0});
    w.head  = add("head", w.neck, {0, 0.15f, 0});
    for (int s = 0; s < 2; ++s) {
        const float side = s ? 1.0f : -1.0f;
        w.upperArm[s] = add(s ? "upper_arm_r" : "upper_arm_l", w.chest, {0.22f * side, 0.18f, 0});
        w.lowerArm[s] = add(s ? "lower_arm_r" : "lower_arm_l", w.upperArm[s], {0, -0.28f, 0});
        w.hand[s]     = add(s ? "hand_r" : "hand_l", w.lowerArm[s], {0, -0.25f, 0});
        w.thigh[s]    = add(s ? "thigh_r" : "thigh_l", w.hips, {0.10f * side, 0, 0});
        w.shin[s]     = add(s ? "shin_r" : "shin_l", w.thigh[s], {0, -0.45f, 0});
        w.foot[s]     = add(s ? "foot_r" : "foot_l", w.shin[s], {0, -0.45f, 0});
        w.toe[s]      = add(s ? "toe_r" : "toe_l", w.foot[s], {0, 0, 0.15f});
    }
    endEntity();
    return w;
}

Scene::Scene() {
    walkers_[0] = addWalker("Läufer A", 3.0f, 0.45f, 0.0f, 1.0f);
    walkers_[1] = addWalker("Läufer B", 4.5f, -0.30f, 2.1f, 1.25f);

    beginEntity("Kran");
    crane_.base    = add("base", -1, {-1.0f, 0, 0.5f});
    crane_.column  = add("column", crane_.base, {0, 1.2f, 0}, {1.0f, 1.3f, 1.0f});
    crane_.boom    = add("boom", crane_.column, {0, 0.3f, 0});
    crane_.arm     = add("arm", crane_.boom, {0, 0, 1.1f}, {0.8f, 0.8f, 1.2f});
    crane_.gripper = add("gripper", crane_.arm, {0, 0, 0.8f});
    crane_.finger[0] = add("finger_l", crane_.gripper, {-0.1f, 0, 0.2f});
    crane_.finger[1] = add("finger_r", crane_.gripper, {0.1f, 0, 0.2f});
    endEntity();

    beginEntity("Mobile");
    mobile_.hub = add("hub", -1, {1.5f, 3.2f, -1.0f}, {1.4f, 1.0f, 0.7f});
    for (int i = 0; i < 4; ++i) {
        const float a = XM_PIDIV2 * static_cast<float>(i);
        char name[20];
        snprintf(name, sizeof(name), "spoke_%d", i);
        mobile_.spoke[i] = add(name, mobile_.hub, {std::cos(a), 0, std::sin(a)});
        snprintf(name, sizeof(name), "weight_%d", i);
        mobile_.weight[i] = add(name, mobile_.spoke[i], {0, -0.6f, 0});
    }
    endEntity();

    world_.resize(nodes_.size());
    update(0, 0);
}

void Scene::animate(const Walker& w, float t) {
    const float a    = t * w.speed + w.phase;
    const float dir  = w.speed >= 0 ? 1.0f : -1.0f;
    const float step = t * std::fabs(w.speed) * w.radius * 2.6f;

    nodes_[w.root].pos = {w.radius * std::sin(a), 0, w.radius * std::cos(a)};
    nodes_[w.root].rot = euler(0, a + dir * XM_PIDIV2, 0);
    nodes_[w.hips].pos.y = 0.95f + 0.03f * std::cos(2 * step);
    nodes_[w.spine].rot = euler(0.05f, 0.12f * std::sin(step), 0);
    nodes_[w.chest].rot = euler(0.04f, 0.15f * std::sin(step), 0.03f * std::sin(step));
    nodes_[w.head].rot  = euler(0.1f * std::sin(t * 0.7f), 0.5f * std::sin(t * 0.9f), 0);
    for (int s = 0; s < 2; ++s) {
        const float swing = std::sin(step + (s ? XM_PI : 0.0f));
        nodes_[w.thigh[s]].rot    = euler(-0.55f * swing, 0, 0);
        nodes_[w.shin[s]].rot     = euler(0.45f + 0.35f * swing, 0, 0);
        nodes_[w.foot[s]].rot     = euler(-0.2f, 0, 0);
        nodes_[w.upperArm[s]].rot = euler(0.5f * swing, 0, s ? 0.12f : -0.12f);
        nodes_[w.lowerArm[s]].rot = euler(-0.6f, 0, 0);
    }
}

void Scene::update(float t, float cameraTime) {
    for (const Walker& w : walkers_) animate(w, t);

    nodes_[crane_.base].rot    = euler(0, 0.5f * t, 0);
    nodes_[crane_.boom].rot    = euler(-0.3f + 0.35f * std::sin(0.8f * t), 0, 0.2f * std::sin(0.5f * t));
    nodes_[crane_.arm].rot     = euler(0.6f + 0.4f * std::sin(1.1f * t), 0.3f * std::sin(0.6f * t), 0);
    nodes_[crane_.gripper].rot = euler(0, 0, 1.5f * t);
    const float open = 0.08f + 0.05f * std::sin(2.0f * t);
    nodes_[crane_.finger[0]].pos.x = -open;
    nodes_[crane_.finger[1]].pos.x = open;

    nodes_[mobile_.hub].rot = euler(0.25f * std::sin(0.4f * t), 0.8f * t, 0.2f * std::cos(0.5f * t));
    for (int i = 0; i < 4; ++i) {
        const float p = t * 1.7f + static_cast<float>(i);
        nodes_[mobile_.spoke[i]].rot     = euler(0.4f * std::sin(p), 0, 0.4f * std::cos(p));
        nodes_[mobile_.weight[i]].scale.y = 1.0f + 0.3f * std::sin(p);
    }

    solveWorld();

    const float a = 0.12f * cameraTime;
    const sim::Vec3 pos{9.0f * std::sin(a), 3.5f + std::sin(0.3f * cameraTime), 9.0f * std::cos(a)};
    const float dx = -pos.x, dy = 1.2f - pos.y, dz = -pos.z;
    camera_.pos  = pos;
    camera_.rot  = euler(std::atan2(-dy, std::sqrt(dx * dx + dz * dz)), std::atan2(dx, dz), 0);
    camera_.fovY = XMConvertToRadians(55.0f);
}

void Scene::solveWorld() {
    std::vector<XMFLOAT4X4> m(nodes_.size());
    for (size_t i = 0; i < nodes_.size(); ++i) {
        const sim::Node& n = nodes_[i];
        XMMATRIX local = XMMatrixScaling(n.scale.x, n.scale.y, n.scale.z) *
                         XMMatrixRotationQuaternion(XMVectorSet(n.rot.x, n.rot.y, n.rot.z, n.rot.w)) *
                         XMMatrixTranslation(n.pos.x, n.pos.y, n.pos.z);
        if (n.parent >= 0) local = local * XMLoadFloat4x4(&m[n.parent]);
        XMStoreFloat4x4(&m[i], local);
        world_[i] = {m[i]._41, m[i]._42, m[i]._43};
    }
}
