// Die simulierte Szene. Weltpositionen entstehen hier mit DirectXMath und dienen
// dem Inspector als unabhängiger Vergleichswert.
#pragma once
#include "sim_layout.h"
#include <vector>

class Scene {
public:
    Scene();
    void update(float t, float cameraTime);

    const std::vector<sim::Entity>& entities() const { return entities_; }
    const std::vector<sim::Node>&   nodes()    const { return nodes_; }
    const std::vector<sim::Vec3>&   world()    const { return world_; }
    const sim::Camera&              camera()   const { return camera_; }

private:
    struct Walker {
        int root, hips, spine, chest, neck, head;
        int upperArm[2], lowerArm[2], hand[2];
        int thigh[2], shin[2], foot[2], toe[2];
        float radius, speed, phase;
    };
    struct Crane  { int base, column, boom, arm, gripper, finger[2]; };
    struct Mobile { int hub, spoke[4], weight[4]; };

    int    add(const char* name, int parent, sim::Vec3 pos, sim::Vec3 scale = {1, 1, 1});
    void   beginEntity(const char* name);
    void   endEntity();
    Walker addWalker(const char* name, float radius, float speed, float phase, float size);
    void   animate(const Walker& w, float t);
    void   solveWorld();

    std::vector<sim::Entity> entities_;
    std::vector<sim::Node>   nodes_;
    std::vector<sim::Vec3>   world_;
    sim::Camera              camera_{};
    Walker                   walkers_[2]{};
    Crane                    crane_{};
    Mobile                   mobile_{};
};
