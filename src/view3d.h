// Einfache 3D-Linienansicht über ImDrawList, von beiden Programmen genutzt.
#pragma once
#include "imgui.h"
#include "sim_layout.h"
#include <algorithm>
#include <cmath>

namespace view3d {

using sim::Vec3;

inline Vec3  operator+(Vec3 a, Vec3 b)  { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec3  operator-(Vec3 a, Vec3 b)  { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec3  operator*(Vec3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
inline float dot(Vec3 a, Vec3 b)        { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline float length(Vec3 a)             { return std::sqrt(dot(a, a)); }
inline Vec3  normalize(Vec3 a)          { float l = length(a); return l > 0 ? a * (1.0f / l) : a; }
inline Vec3  cross(Vec3 a, Vec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

struct Aabb { Vec3 lo, hi; };

inline Aabb bounds(const Vec3* p, size_t n, float pad) {
    Aabb b{{1e9f, 1e9f, 1e9f}, {-1e9f, -1e9f, -1e9f}};
    for (size_t i = 0; i < n; ++i) {
        b.lo = {std::min(b.lo.x, p[i].x), std::min(b.lo.y, p[i].y), std::min(b.lo.z, p[i].z)};
        b.hi = {std::max(b.hi.x, p[i].x), std::max(b.hi.y, p[i].y), std::max(b.hi.z, p[i].z)};
    }
    const Vec3 d{pad, pad, pad};
    return {b.lo - d, b.hi + d};
}

struct View {
    Vec3   pos, right, up, fwd;
    float  fovY;
    ImVec2 origin, size;

    static constexpr float kNear = 0.05f;

    Vec3 toView(Vec3 p) const {
        const Vec3 d = p - pos;
        return {dot(d, right), dot(d, up), dot(d, fwd)};
    }
    ImVec2 toScreen(Vec3 v) const {
        const float f = size.y * 0.5f / std::tan(fovY * 0.5f);
        return {origin.x + size.x * 0.5f + v.x * f / v.z,
                origin.y + size.y * 0.5f - v.y * f / v.z};
    }
    void line(ImDrawList* dl, Vec3 a, Vec3 b, ImU32 col, float thickness = 1.0f) const {
        Vec3 va = toView(a), vb = toView(b);
        if (va.z < kNear && vb.z < kNear) return;
        if (va.z < kNear) va = va + (vb - va) * ((kNear - va.z) / (vb.z - va.z));
        if (vb.z < kNear) vb = vb + (va - vb) * ((kNear - vb.z) / (va.z - vb.z));
        dl->AddLine(toScreen(va), toScreen(vb), col, thickness);
    }
    void dotAt(ImDrawList* dl, Vec3 p, ImU32 col, float radius) const {
        const Vec3 v = toView(p);
        if (v.z >= kNear) dl->AddCircleFilled(toScreen(v), radius, col);
    }
    void label(ImDrawList* dl, Vec3 p, ImU32 col, const char* text) const {
        const Vec3 v = toView(p);
        if (v.z >= kNear) dl->AddText(toScreen(v), col, text);
    }
    void box(ImDrawList* dl, const Aabb& b, ImU32 col, float thickness = 1.0f) const {
        Vec3 c[8];
        for (int i = 0; i < 8; ++i)
            c[i] = {(i & 1) ? b.hi.x : b.lo.x, (i & 2) ? b.hi.y : b.lo.y, (i & 4) ? b.hi.z : b.lo.z};
        for (int i = 0; i < 8; ++i)
            for (int bit = 1; bit < 8; bit <<= 1)
                if (!(i & bit)) line(dl, c[i], c[i | bit], col, thickness);
    }
    void grid(ImDrawList* dl, int half, ImU32 col) const {
        const float h = static_cast<float>(half);
        for (int i = -half; i <= half; ++i) {
            const float t = static_cast<float>(i);
            line(dl, {t, 0, -h}, {t, 0, h}, col);
            line(dl, {-h, 0, t}, {h, 0, t}, col);
        }
    }
};

} // namespace view3d
