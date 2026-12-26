// Eigene Matrizenrechnung des Inspectors, bewusst ohne DirectXMath, damit der Vergleich
// mit sim.exe zwei unabhängige Implementierungen gegenüberstellt.
// Spaltenvektoren: Welt = Eltern * Lokal, die Position steht in der vierten Spalte.
#pragma once
#include "sim_layout.h"
#include <vector>

struct Mat4 { float m[4][4]; };

inline Mat4 mul(const Mat4& a, const Mat4& b) {
    Mat4 r{};
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j)
            for (int k = 0; k < 4; ++k) r.m[i][j] += a.m[i][k] * b.m[k][j];
    return r;
}

inline Mat4 trs(const sim::Vec3& t, const sim::Quat& q, const sim::Vec3& s) {
    const float xx = q.x * q.x, yy = q.y * q.y, zz = q.z * q.z;
    const float xy = q.x * q.y, xz = q.x * q.z, yz = q.y * q.z;
    const float wx = q.w * q.x, wy = q.w * q.y, wz = q.w * q.z;
    return {{{(1 - 2 * (yy + zz)) * s.x, 2 * (xy - wz) * s.y,       2 * (xz + wy) * s.z,       t.x},
             {2 * (xy + wz) * s.x,       (1 - 2 * (xx + zz)) * s.y, 2 * (yz - wx) * s.z,       t.y},
             {2 * (xz - wy) * s.x,       2 * (yz + wx) * s.y,       (1 - 2 * (xx + yy)) * s.z, t.z},
             {0, 0, 0, 1}}};
}

inline sim::Vec3 column(const Mat4& m, int c) { return {m.m[0][c], m.m[1][c], m.m[2][c]}; }

// false, wenn ein Knoten auf einen ungültigen oder späteren Elternknoten verweist.
inline bool solveWorld(const std::vector<sim::Node>& nodes, std::vector<Mat4>& world) {
    world.resize(nodes.size());
    for (size_t i = 0; i < nodes.size(); ++i) {
        const sim::Node& n = nodes[i];
        if (n.parent < -1 || n.parent >= static_cast<int>(i)) return false;
        const Mat4 local = trs(n.pos, n.rot, n.scale);
        world[i] = n.parent < 0 ? local : mul(world[n.parent], local);
    }
    return true;
}
