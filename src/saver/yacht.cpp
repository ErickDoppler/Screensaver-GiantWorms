#include "yacht.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>

#include "gfx/gl.hpp"

using namespace mc;
namespace worm = mc::world::worm;

namespace {

using mc::lerp;

#include "yacht_shaders.inc"

// What a thing is made of (yacht_shaders.inc has the same numbers).
enum Stuff { kHull, kTeak, kCarbon, kBrass, kGlass, kNeon, kSail, kLeather, kGauge, kScreen, kRope, kWood, kSteel, kCoat };
// What turns by itself.
enum Joint { kStill, kWheelPort, kWheelStar, kRudder, kBoom, kJib, kScanner, kCaptain, kJoints };
enum Colour { kCyan, kMagenta, kAmber };

struct Point {
    Vec3 at, normal;
    Vec2 uv;
    std::uint8_t kind[4];   // stuff, joint, its own, (wires) how thick in half millimetres or (sails) how far it bellies out
};

constexpr float kBow = -15.0f, kLong = 29.0f, kSole = 1.08f;
const Vec3 kWheelAt{1.15f, kSole + 1.06f, 8.98f};

float along(float z) { return std::clamp((z - kBow) / kLong, 0.0f, 1.0f); }
float deckY(float s) { return 1.50f + 0.80f * std::pow(1.0f - s, 2.2f) + 0.10f * s * s; }
float keelY(float s) { return s < 0.5f ? lerp(-0.55f, -1.15f, smoothstep(0.0f, 0.35f, s)) : lerp(-1.15f, 0.35f, std::pow((s - 0.5f) / 0.5f, 2.0f)); }
float halfBeam(float s) {
    const float f = s < 0.6f ? std::pow(std::max(1.0f - (1.0f - s / 0.6f) * (1.0f - s / 0.6f), 0.0f), 0.62f) : 1.0f - 0.24f * std::pow((s - 0.6f) / 0.4f, 2.0f);
    return 0.06f + 3.2f * f;
}
Vec3 hullAt(float s, float q) {   // q 0 at the sheer, 1 at the keel
    const float a = q * 0.5f * kPi, p = lerp(1.05f, 0.50f, smoothstep(0.0f, 0.45f, s));
    return {halfBeam(s) * std::pow(std::max(std::cos(a), 0.0f), p), lerp(deckY(s), keelY(s), std::pow(std::sin(a), 1.35f)), kBow + kLong * s};
}
float hullX(float s, float y) {
    float lo = 0.0f, hi = 1.0f;
    for (int i = 0; i < 20; ++i) (hullAt(s, 0.5f * (lo + hi)).y > y ? lo : hi) = 0.5f * (lo + hi);
    return hullAt(s, lo).x;
}

struct Maker {
    std::vector<Point> points;
    std::vector<std::uint32_t> index;
    int stuff = kHull, joint = kStill, own = 0;

    using Surface = std::function<Vec3(float, float)>;
    std::uint32_t add(Vec3 at, Vec3 n, Vec2 uv, int o, int extra = 0) {
        points.push_back({at, n, uv, {static_cast<std::uint8_t>(stuff), static_cast<std::uint8_t>(joint), static_cast<std::uint8_t>(std::clamp(o, 0, 255)), static_cast<std::uint8_t>(std::clamp(extra, 0, 255))}});
        return static_cast<std::uint32_t>(points.size() - 1);
    }
    // A surface over 0..1, 0..1, smooth; `uv` and `o` say what is written on it.
    void surface(int nu, int nv, const Surface& f, const std::function<Vec2(Vec3, float, float)>& uv, const std::function<int(Vec3, float, float)>& o = {}, const std::function<int(float, float)>& extra = {}) {
        const auto base = static_cast<std::uint32_t>(points.size());
        for (int j = 0; j <= nv; ++j)
            for (int i = 0; i <= nu; ++i) {
                const float u = static_cast<float>(i) / static_cast<float>(nu), v = static_cast<float>(j) / static_cast<float>(nv), e = 2e-3f;
                const Vec3 p = f(u, v), du = f(std::min(u + e, 1.0f), v) - f(std::max(u - e, 0.0f), v), dv = f(u, std::min(v + e, 1.0f)) - f(u, std::max(v - e, 0.0f));
                Vec3 n = cross(du, dv);
                n = length(n) > 1e-10f ? normalize(n) : Vec3{0.0f, 1.0f, 0.0f};
                add(p, n, uv(p, u, v), o ? o(p, u, v) : own, extra ? extra(u, v) : 0);
            }
        for (int j = 0; j < nv; ++j)
            for (int i = 0; i < nu; ++i) {
                const std::uint32_t a = base + static_cast<std::uint32_t>(j * (nu + 1) + i), b = a + 1, c = a + static_cast<std::uint32_t>(nu + 1), d = c + 1;
                index.insert(index.end(), {a, b, c, b, d, c});
            }
    }
    void quad(Vec3 a, Vec3 b, Vec3 c, Vec3 d, Vec2 size) {   // a b along, a d across
        const Vec3 n = normalize(cross(b - a, d - a));
        const std::uint32_t i = add(a, n, {0.0f, 0.0f}, own);
        add(b, n, {size.x, 0.0f}, own);
        add(c, n, {size.x, size.y}, own);
        add(d, n, {0.0f, size.y}, own);
        index.insert(index.end(), {i, i + 1, i + 2, i, i + 2, i + 3});
    }
    // A box whose top may be smaller than its foot.
    void box(Vec3 foot, Vec3 half, Vec2 top = {1.0f, 1.0f}) {
        Vec3 p[8];
        for (int k = 0; k < 8; ++k) {
            const bool up = (k & 4) != 0;
            const float sx = (k == 1 || k == 2 || k == 5 || k == 6) ? 1.0f : -1.0f, sz = (k & 2) ? 1.0f : -1.0f;
            p[k] = foot + Vec3{sx * half.x * (up ? top.x : 1.0f), up ? 2.0f * half.y : 0.0f, sz * half.z * (up ? top.y : 1.0f)};
        }
        const Vec2 side{2.0f * half.x, 2.0f * half.y}, wide{2.0f * half.z, 2.0f * half.y};
        quad(p[0], p[1], p[5], p[4], side);
        quad(p[1], p[2], p[6], p[5], wide);
        quad(p[2], p[3], p[7], p[6], side);
        quad(p[3], p[0], p[4], p[7], wide);
        quad(p[4], p[5], p[6], p[7], {2.0f * half.x, 2.0f * half.z});
    }
    void tube(const std::vector<Vec3>& way, float r, int sides = 8, bool wire = false) {
        if (way.size() < 2) return;
        const auto base = static_cast<std::uint32_t>(points.size());
        Vec3 side{0.0f, 0.0f, 0.0f};
        float run = 0.0f;
        for (std::size_t i = 0; i < way.size(); ++i) {
            const Vec3 t = normalize(way[std::min(i + 1, way.size() - 1)] - way[i ? i - 1 : 0]);
            if (i == 0) side = normalize(cross(t, std::abs(t.y) < 0.9f ? Vec3{0.0f, 1.0f, 0.0f} : Vec3{1.0f, 0.0f, 0.0f}));
            else side = normalize(side - t * dot(side, t)), run += length(way[i] - way[i - 1]);
            const Vec3 up = cross(side, t);
            for (int k = 0; k <= sides; ++k) {
                const float a = kTau * static_cast<float>(k) / static_cast<float>(sides);
                const Vec3 n = side * std::cos(a) + up * std::sin(a);
                add(way[i] + n * r, n, {run, r * a}, own, wire ? std::max(static_cast<int>(r * 2000.0f), 1) : 0);
            }
        }
        for (std::size_t i = 0; i + 1 < way.size(); ++i)
            for (int k = 0; k < sides; ++k) {
                const std::uint32_t a = base + static_cast<std::uint32_t>(static_cast<int>(i) * (sides + 1) + k), b = a + 1, c = a + static_cast<std::uint32_t>(sides + 1), d = c + 1;
                index.insert(index.end(), {a, b, c, b, d, c});
            }
    }
    void wire(Vec3 a, Vec3 b, float r) { tube({a, b}, r, 5, true); }
    // Turned on a lathe: profile (radius, height) about `axis` from `foot`.
    void lathe(Vec3 foot, Vec3 axis, const std::vector<Vec2>& profile, int sides = 20) {
        axis = normalize(axis);
        const Vec3 a = normalize(cross(axis, std::abs(axis.y) < 0.9f ? Vec3{0.0f, 1.0f, 0.0f} : Vec3{1.0f, 0.0f, 0.0f})), b = cross(axis, a);
        for (std::size_t i = 0; i + 1 < profile.size(); ++i) {   // (each step with edges of its own)
            const Vec2 p = profile[i], q = profile[i + 1];
            const Vec2 n2 = normalize(Vec2{q.y - p.y, p.x - q.x});
            const auto base = static_cast<std::uint32_t>(points.size());
            for (int k = 0; k <= sides; ++k) {
                const float t = kTau * static_cast<float>(k) / static_cast<float>(sides);
                const Vec3 o = a * std::cos(t) + b * std::sin(t), n = o * n2.x + axis * n2.y;
                add(foot + o * p.x + axis * p.y, n, {t, p.y}, own);
                add(foot + o * q.x + axis * q.y, n, {t, q.y}, own);
            }
            for (int k = 0; k < sides; ++k) {
                const std::uint32_t c = base + static_cast<std::uint32_t>(2 * k);
                index.insert(index.end(), {c, c + 1, c + 2, c + 1, c + 3, c + 2});
            }
        }
    }
    // A round face with -1..1 on it, `right` and `up` its axes.
    void disc(Vec3 at, Vec3 right, Vec3 up, float r, int sides = 28) {
        const Vec3 n = normalize(cross(right, up));
        const std::uint32_t c = add(at, n, {0.0f, 0.0f}, own);
        for (int k = 0; k <= sides; ++k) {
            const float a = kTau * static_cast<float>(k) / static_cast<float>(sides);
            add(at + right * (r * std::cos(a)) + up * (r * std::sin(a)), n, {std::cos(a), std::sin(a)}, own);
            if (k) index.insert(index.end(), {c, c + static_cast<std::uint32_t>(k), c + static_cast<std::uint32_t>(k) + 1});
        }
    }
    void ring(Vec3 at, Vec3 right, Vec3 up, float r, float thick, int round = 40, int sides = 10) {
        std::vector<Vec3> way;
        for (int k = 0; k <= round; ++k) {
            const float a = kTau * static_cast<float>(k) / static_cast<float>(round);
            way.push_back(at + right * (r * std::cos(a)) + up * (r * std::sin(a)));
        }
        tube(way, thick, sides);
    }
    // A wing: along `way`, so wide fore and aft, so thick.
    struct Rib { Vec3 at; float chord, thick; };
    void wing(const std::vector<Rib>& ribs) {
        const auto n = static_cast<float>(ribs.size() - 1);
        auto rib = [&](float v) {
            const float f = std::clamp(v * n, 0.0f, n);
            const auto i = std::min(static_cast<std::size_t>(f), ribs.size() - 2);
            const float t = f - static_cast<float>(i);
            return Rib{lerp(ribs[i].at, ribs[i + 1].at, t), lerp(ribs[i].chord, ribs[i + 1].chord, t), lerp(ribs[i].thick, ribs[i + 1].thick, t)};
        };
        surface(20, static_cast<int>(ribs.size() - 1) * 3, [&](float u, float v) {
            const Rib r = rib(v);
            const Vec3 t = normalize(rib(std::min(v + 0.02f, 1.0f)).at - rib(std::max(v - 0.02f, 0.0f)).at), side = normalize(cross(t, Vec3{0.0f, 0.0f, 1.0f}));
            const float a = kTau * u, c = std::cos(a);
            return r.at + Vec3{0.0f, 0.0f, -0.5f * r.chord * c} + side * (r.thick * std::sin(a) * (0.62f + 0.38f * c));
        }, [](Vec3, float u, float v) { return Vec2{u, v * 8.0f}; });
    }
    void into(gfx::Mesh& mesh) const {
        const gfx::Attribute layout[] = {{0, 3, GL_FLOAT, false, offsetof(Point, at)}, {1, 3, GL_FLOAT, false, offsetof(Point, normal)}, {2, 2, GL_FLOAT, false, offsetof(Point, uv)}, {3, 4, GL_UNSIGNED_BYTE, false, offsetof(Point, kind)}};
        mesh.create(points.data(), points.size() * sizeof(Point), index.data(), index.size(), layout, 4, sizeof(Point));
    }
};

Mat4 about(Vec3 pivot, Vec3 axis, float a) {
    const float c = std::cos(a), s = std::sin(a), k = 1.0f - c;
    const Vec3 x{c + axis.x * axis.x * k, axis.y * axis.x * k + axis.z * s, axis.z * axis.x * k - axis.y * s}, y{axis.x * axis.y * k - axis.z * s, c + axis.y * axis.y * k, axis.z * axis.y * k + axis.x * s},
        z{axis.x * axis.z * k + axis.y * s, axis.y * axis.z * k - axis.x * s, c + axis.z * axis.z * k};
    const Vec3 t = pivot - (x * pivot.x + y * pivot.y + z * pivot.z);
    Mat4 m;
    m.m[0] = x.x; m.m[1] = x.y; m.m[2] = x.z;
    m.m[4] = y.x; m.m[5] = y.y; m.m[6] = y.z;
    m.m[8] = z.x; m.m[9] = z.y; m.m[10] = z.z;
    m.m[12] = t.x; m.m[13] = t.y; m.m[14] = t.z;
    return m;
}

constexpr float kMastZ = -2.6f, kMastTop = 34.0f, kBoomY = 3.95f;

// The coachroof: a low trunk forward and the house behind it. `u` round it from side to side, over the top.
Vec3 roofAt(float u, float z, float from, float to, float wide, float high, float slope) {
    const float t = std::clamp((z - from) / (to - from), 0.0f, 1.0f), a = kPi * u, c = std::cos(a), s = std::sin(a);
    const float w = wide * std::pow(std::clamp(1.0f - std::pow(1.0f - std::min(t / 0.45f, 1.0f), 2.4f), 0.0f, 1.0f), 0.55f), h = high * smoothstep(-0.02f, slope, t);
    return {-w * (c < 0.0f ? -1.0f : 1.0f) * std::pow(std::abs(c), 0.36f) * (1.0f - 0.10f * s), deckY(along(z)) - 0.02f + h * std::pow(s, 0.55f), z};
}

}  // namespace

void Yacht::build() {
    Maker m;
    auto plain = [](Vec3 p, float, float) { return Vec2{p.z, p.y}; };
    auto flat = [](Vec3 p, float, float) { return Vec2{p.x, p.z}; };
    // ---- the hull
    for (const float side : {-1.0f, 1.0f}) {
        m.stuff = kHull;
        m.surface(72, 26, [&](float u, float v) { const Vec3 p = hullAt(u, v); return Vec3{p.x * side, p.y, p.z}; }, plain, [](Vec3 p, float u, float) { return static_cast<int>((deckY(u) - p.y) * 64.0f); });
        // The toe rail and her light along the sheer.
        std::vector<Vec3> sheer, light;
        for (int i = 0; i <= 60; ++i) {
            const float s = static_cast<float>(i) / 60.0f;
            const Vec3 p = hullAt(s, 0.0f);
            sheer.push_back({p.x * side, p.y + 0.03f, p.z});
            const float y = deckY(s) - 0.13f;
            light.push_back({(hullX(s, y) + 0.012f) * side, y, p.z});
        }
        m.stuff = kWood;
        m.tube(sheer, 0.055f, 8);
        m.stuff = kNeon;
        m.own = kCyan;
        m.tube(light, 0.016f, 6, true);
        // Portholes.
        for (const float z : {-9.6f, -7.2f, -5.0f, -2.9f, -0.8f, 6.0f, 8.0f, 10.0f}) {
            const float s = along(z), y = deckY(s) - 0.62f, x = hullX(s, y) * side, e = 0.2f;
            const Vec3 fore = normalize(Vec3{(hullX(along(z - e), y) - hullX(along(z + e), y)) * side, 0.0f, -2.0f * e}), up = normalize(Vec3{(hullX(s, y + e) - hullX(s, y - e)) * side, 2.0f * e, 0.0f}), o = normalize(cross(up, fore)) * side;
            m.stuff = kBrass;
            m.own = 0;
            m.ring(Vec3{x, y, z} + o * 0.01f, fore, up, 0.165f, 0.030f, 24, 8);
            m.stuff = kNeon;
            m.own = kAmber;
            m.disc(Vec3{x, y, z} + o * 0.014f, fore, up, 0.15f, 20);
        }
        // The lifelines.
        std::vector<Vec3> upper, lower;
        for (int i = 0; i <= 13; ++i) {
            const float s = 0.035f + 0.95f * static_cast<float>(i) / 13.0f;
            const Vec3 p = hullAt(s, 0.0f), foot{(p.x - 0.07f) * side, p.y + 0.03f, p.z};
            m.stuff = kSteel;
            m.own = 0;
            m.wire(foot, foot + Vec3{0.0f, 0.66f, 0.0f}, 0.013f);
            upper.push_back(foot + Vec3{0.0f, 0.66f, 0.0f});
            lower.push_back(foot + Vec3{0.0f, 0.34f, 0.0f});
        }
        m.tube(upper, 0.006f, 5, true);
        m.tube(lower, 0.005f, 5, true);
        // Her foils: out of the bottom, curving out and down, and back in under her.
        m.stuff = kCarbon;
        m.own = 1;
        std::vector<Maker::Rib> ribs;
        for (int i = 0; i <= 16; ++i) {
            const float t = static_cast<float>(i) / 16.0f, turn = smoothstep(0.50f, 0.72f, t);
            const Vec3 down{lerp(1.7f, 4.9f, std::min(t / 0.62f, 1.0f)), lerp(-0.55f, -4.35f, std::pow(std::min(t / 0.62f, 1.0f), 1.25f)), -0.9f + 0.7f * t}, in{lerp(4.9f, 1.9f, std::clamp((t - 0.6f) / 0.4f, 0.0f, 1.0f)), -4.35f + 0.45f * smoothstep(0.6f, 1.0f, t), -0.6f + 0.5f * t};
            const Vec3 p = lerp(down, in, turn);
            ribs.push_back({{p.x * side, p.y, p.z}, lerp(1.25f, 0.42f, t * t), lerp(0.10f, 0.022f, t)});
        }
        m.wing(ribs);
        m.stuff = kNeon;
        m.own = kMagenta;
        std::vector<Vec3> edge;
        for (const auto& r : ribs) edge.push_back(r.at + Vec3{0.0f, 0.0f, -0.5f * r.chord});
        m.tube(edge, 0.010f, 5, true);
    }
    m.own = 0;
    // The transom, with her light across it.
    m.stuff = kWood;
    m.surface(16, 12, [](float u, float v) { const Vec3 p = hullAt(1.0f, v); return Vec3{p.x * (2.0f * u - 1.0f), p.y, p.z}; }, [](Vec3 p, float, float) { return Vec2{p.x, p.y}; });
    m.stuff = kNeon;
    m.own = kMagenta;
    m.tube({{-1.6f, 1.18f, 14.03f}, {1.6f, 1.18f, 14.03f}}, 0.022f, 6, true);
    // The fin under her, and the rudder with its wings.
    m.stuff = kCarbon;
    m.own = 1;
    m.wing({{{0.0f, -0.9f, 0.9f}, 1.9f, 0.13f}, {{0.0f, -2.2f, 1.0f}, 1.6f, 0.11f}, {{0.0f, -3.5f, 1.15f}, 1.3f, 0.09f}});
    m.joint = kRudder;
    m.wing({{{0.0f, 0.2f, 12.6f}, 0.95f, 0.075f}, {{0.0f, -2.0f, 12.65f}, 0.80f, 0.06f}, {{0.0f, -4.5f, 12.75f}, 0.62f, 0.045f}});
    m.wing({{{-1.75f, -4.35f, 12.9f}, 0.22f, 0.015f}, {{-0.8f, -4.45f, 12.8f}, 0.48f, 0.035f}, {{0.0f, -4.5f, 12.75f}, 0.60f, 0.045f}, {{0.8f, -4.45f, 12.8f}, 0.48f, 0.035f}, {{1.75f, -4.35f, 12.9f}, 0.22f, 0.015f}});
    m.joint = kStill;
    m.own = 0;

    // ---- the deck, with the cockpit let into it
    constexpr float kFore = 5.5f, kAft = 11.9f;
    auto inner = [](float z) { return halfBeam(along(z)) - 0.62f; };
    auto deck = [&](float z0, float z1, float a, float b, int nx, int nz) {   // a, b: -1..1 across, or the cockpit's edge (beyond 2)
        auto edge = [&](float e, float z) { return std::abs(e) > 2.0f ? (e > 0.0f ? inner(z) : -inner(z)) : e * halfBeam(along(z)); };
        m.surface(nx, nz, [&](float u, float v) {
            const float z = lerp(z0, z1, v), x = lerp(edge(a, z), edge(b, z), u), w = x / halfBeam(along(z));
            return Vec3{x, deckY(along(z)) + 0.07f * (1.0f - w * w), z};
        }, flat);
    };
    m.stuff = kTeak;
    deck(kBow, kFore, -1.0f, 1.0f, 12, 40);
    deck(kAft, kBow + kLong, -1.0f, 1.0f, 12, 6);
    deck(kFore, kAft, -1.0f, -3.0f, 3, 12);
    deck(kFore, kAft, 3.0f, 1.0f, 3, 12);
    m.surface(8, 12, [&](float u, float v) { const float z = lerp(kFore, kAft, v); return Vec3{lerp(-inner(z), inner(z), u), kSole, z}; }, flat);
    m.stuff = kWood;
    for (const float side : {-1.0f, 1.0f})
        m.surface(12, 2, [&](float u, float v) { const float z = lerp(kFore, kAft, u); return Vec3{inner(z) * side, lerp(kSole, deckY(along(z)) + 0.07f, v), z}; }, plain);
    for (const float z : {kFore, kAft}) m.quad({-inner(z), kSole, z}, {inner(z), kSole, z}, {inner(z), deckY(along(z)) + 0.07f, z}, {-inner(z), deckY(along(z)) + 0.07f, z}, {2.0f * inner(z), 0.6f});
    // Benches with cushions, and a low light under them.
    for (const float side : {-1.0f, 1.0f}) {
        m.stuff = kWood;
        m.box({side * (inner(6.8f) - 0.31f), kSole, 6.85f}, {0.30f, 0.20f, 1.15f});
        m.stuff = kLeather;
        m.box({side * (inner(6.8f) - 0.31f), kSole + 0.40f, 6.85f}, {0.29f, 0.055f, 1.12f}, {0.94f, 0.98f});
        m.box({side * (inner(6.8f) - 0.06f), kSole + 0.50f, 6.85f}, {0.06f, 0.17f, 1.12f}, {0.7f, 0.97f});
        m.stuff = kNeon;
        m.own = kAmber;
        m.tube({{side * (inner(6.8f) - 0.62f), kSole + 0.05f, 5.75f}, {side * (inner(6.8f) - 0.62f), kSole + 0.05f, 7.95f}}, 0.010f, 5, true);
        m.own = 0;
    }

    // ---- the coachroof: the trunk, and the house with its windows
    m.stuff = kWood;
    m.surface(28, 26, [](float u, float v) { return roofAt(u, lerp(-8.4f, 0.5f, v), -8.4f, 0.5f, 1.75f, 0.42f, 0.5f); }, [](Vec3 p, float, float) { return Vec2{p.z, p.x}; });
    {
        const float rows[] = {0.0f, 0.028f, 0.030f, 0.066f, 0.068f, 0.16f, 0.30f, 0.5f, 0.70f, 0.84f, 0.932f, 0.934f, 0.970f, 0.972f, 1.0f};   // (the windows between 0.030 and 0.066)
        const float lines[] = {0.0f, 0.06f, 0.14f, 0.22f, 0.30f, 0.36f, 0.365f, 0.56f, 0.575f, 0.76f, 0.775f, 0.93f, 0.94f, 1.0f};
        const int nr = static_cast<int>(std::size(rows)) - 1, nl = static_cast<int>(std::size(lines)) - 1;
        for (int j = 0; j < nl; ++j)
            for (int i = 0; i < nr; ++i) {
                const bool side = (i == 2 || i == 11) && (j == 6 || j == 8 || j == 10), front = j >= 2 && j <= 3 && i >= 4 && i <= 9;
                m.stuff = side || front ? kGlass : kWood;
                m.surface(i == 6 || i == 7 ? 6 : 3, 4, [&](float u, float v) { return roofAt(lerp(rows[i], rows[i + 1], u), lerp(-1.4f, 5.45f, lerp(lines[j], lines[j + 1], v)), -1.4f, 5.45f, 1.95f, 1.18f, 0.42f); }, [](Vec3 p, float, float) { return Vec2{p.z, p.x}; });
            }
        // The bulkhead: closed, with a door of glass in it.
        m.stuff = kWood;
        m.surface(28, 6, [](float u, float v) { const Vec3 p = roofAt(u, 5.45f, -1.4f, 5.45f, 1.95f, 1.18f, 0.42f); return Vec3{p.x, lerp(kSole, p.y, v), 5.45f}; }, [](Vec3 p, float, float) { return Vec2{p.x, p.y}; });
        m.stuff = kGlass;
        m.own = 1;
        m.quad({-0.36f, kSole + 0.12f, 5.47f}, {0.36f, kSole + 0.12f, 5.47f}, {0.36f, kSole + 1.38f, 5.47f}, {-0.36f, kSole + 1.38f, 5.47f}, {0.72f, 1.26f});
        m.own = 0;
        m.stuff = kBrass;
        m.tube({{-0.37f, kSole + 0.11f, 5.48f}, {-0.37f, kSole + 1.39f, 5.48f}, {0.37f, kSole + 1.39f, 5.48f}, {0.37f, kSole + 0.11f, 5.48f}}, 0.014f, 6);
        // Light round the foot of the house.
        m.stuff = kNeon;
        m.own = kMagenta;
        for (const float side : {-1.0f, 1.0f}) {
            std::vector<Vec3> w;
            for (int i = 0; i <= 20; ++i) {
                const float z = lerp(-0.6f, 5.4f, static_cast<float>(i) / 20.0f);
                const Vec3 p = roofAt(0.0f, z, -1.4f, 5.45f, 1.95f, 1.18f, 0.42f);
                w.push_back({(std::abs(p.x) + 0.03f) * side, deckY(along(z)) + 0.07f, z});
            }
            m.tube(w, 0.012f, 5, true);
        }
        m.own = 0;
    }
    // Hatches and winches.
    for (const float z : {-11.4f, -9.4f}) {
        const float y = deckY(along(z)) + 0.07f;
        m.stuff = kSteel;
        m.box({0.0f, y, z}, {0.36f, 0.030f, 0.36f}, {0.95f, 0.95f});
        m.stuff = kGlass;
        m.quad({-0.31f, y + 0.062f, z - 0.31f}, {0.31f, y + 0.062f, z - 0.31f}, {0.31f, y + 0.062f, z + 0.31f}, {-0.31f, y + 0.062f, z + 0.31f}, {0.62f, 0.62f});
    }
    const std::vector<Vec2> winch = {{0.0f, 0.0f}, {0.16f, 0.0f}, {0.16f, 0.05f}, {0.105f, 0.09f}, {0.095f, 0.20f}, {0.13f, 0.25f}, {0.13f, 0.29f}, {0.05f, 0.31f}, {0.0f, 0.31f}};
    for (const float side : {-1.0f, 1.0f})
        for (const Vec2 p : {Vec2{inner(7.4f) + 0.28f, 7.4f}, Vec2{inner(9.6f) + 0.28f, 9.6f}, Vec2{0.85f, -3.9f}}) {
            m.stuff = kSteel;
            m.lathe({side * p.x, deckY(along(p.y)) + (p.y < 0.0f ? 0.42f : 0.05f), p.y}, {0.0f, 1.0f, 0.0f}, winch, 18);
        }
    // The bowsprit, its stay, and a lamp.
    m.stuff = kWood;
    m.tube({{0.0f, 2.22f, -13.4f}, {0.0f, 2.32f, -15.2f}, {0.0f, 2.42f, -17.6f}}, 0.085f, 10);
    m.stuff = kBrass;
    m.lathe({0.0f, 2.42f, -17.55f}, {0.0f, 0.04f, -1.0f}, {{0.10f, 0.0f}, {0.10f, 0.16f}, {0.0f, 0.24f}}, 14);
    m.stuff = kSteel;
    m.wire({0.0f, 2.38f, -17.5f}, {0.0f, 0.1f, -14.98f}, 0.012f);

    // ---- the helms: a post with round dials and a green tube, and a wheel of wood
    for (int h = 0; h < 2; ++h) {
        const float x = h ? kWheelAt.x : -kWheelAt.x;
        m.joint = kStill;
        m.stuff = kWood;
        m.box({x, kSole, 8.55f}, {0.25f, 0.56f, 0.17f}, {0.80f, 0.80f});
        // The head of it leans back to whoever stands there.
        const float lean = 0.80f;
        const Vec3 up{0.0f, std::cos(lean), -std::sin(lean)}, out{0.0f, std::sin(lean), std::cos(lean)}, right{1.0f, 0.0f, 0.0f}, c{x, kSole + 1.25f, 8.58f};
        auto at = [&](float a, float b, float o) { return c + right * a + up * b + out * o; };
        m.stuff = kWood;
        m.own = 0;
        m.quad(at(-0.36f, -0.17f, 0.0f), at(0.36f, -0.17f, 0.0f), at(0.36f, 0.17f, 0.0f), at(-0.36f, 0.17f, 0.0f), {0.72f, 0.34f});
        for (int k = 0; k < 4; ++k) {
            const float a = k == 0 ? -0.36f : 0.36f, b = k == 2 ? 0.17f : -0.17f;
            if (k < 2) m.quad(at(a, -0.17f, 0.0f), at(a, 0.17f, 0.0f), at(a * 0.75f, 0.12f, -0.22f), at(a * 0.75f, -0.12f, -0.22f), {0.34f, 0.2f});
            else m.quad(at(-0.36f, b * (k == 2 ? 1.0f : 1.0f), 0.0f), at(0.36f, b, 0.0f), at(0.27f, b * 0.7f, -0.22f), at(-0.27f, b * 0.7f, -0.22f), {0.72f, 0.2f});
        }
        m.stuff = kBrass;
        m.tube({at(-0.36f, -0.17f, 0.005f), at(0.36f, -0.17f, 0.005f), at(0.36f, 0.17f, 0.005f), at(-0.36f, 0.17f, 0.005f), at(-0.36f, -0.17f, 0.005f)}, 0.009f, 6);
        // The dials: how fast, where to, how much of her power.
        const Vec2 dial[3] = {{-0.255f, 0.065f}, {0.255f, 0.065f}, {0.255f, -0.095f}};
        const float size[3] = {0.085f, 0.085f, 0.052f};
        for (int k = 0; k < 3; ++k) {
            m.stuff = kBrass;
            m.own = 0;
            m.ring(at(dial[k].x, dial[k].y, 0.008f), right, up, size[k], 0.009f, 30, 8);
            m.stuff = kGauge;
            m.own = k;
            m.disc(at(dial[k].x, dial[k].y, 0.008f), right, up, size[k]);
        }
        // The tube: what is round her, the worms among it.
        m.stuff = kBrass;
        m.own = 0;
        m.ring(at(0.0f, 0.0f, 0.010f), right, up, 0.142f, 0.012f, 36, 8);
        m.stuff = kScreen;
        m.disc(at(0.0f, 0.0f, 0.010f), right, up, 0.138f, 36);
        m.stuff = kNeon;
        for (int k = 0; k < 4; ++k) {
            m.own = k % 3;
            m.lathe(at(-0.315f + 0.042f * static_cast<float>(k), -0.10f, 0.0f), out, {{0.011f, 0.0f}, {0.011f, 0.010f}, {0.0f, 0.014f}}, 10);
        }
        m.own = 0;
        // The wheel.
        const Vec3 hub{x, kWheelAt.y, kWheelAt.z};
        m.stuff = kSteel;
        m.tube({{x, kWheelAt.y, 8.60f}, hub}, 0.030f, 10);
        m.joint = h ? kWheelStar : kWheelPort;
        const Vec3 y{0.0f, 1.0f, 0.0f};
        m.stuff = kWood;
        m.ring(hub, right, y, 0.50f, 0.021f, 48, 10);
        m.stuff = kBrass;
        m.lathe(hub - Vec3{0.0f, 0.0f, 0.045f}, {0.0f, 0.0f, 1.0f}, {{0.075f, 0.0f}, {0.085f, 0.03f}, {0.075f, 0.08f}, {0.03f, 0.10f}, {0.0f, 0.10f}}, 20);
        m.ring(hub + Vec3{0.0f, 0.0f, 0.021f}, right, y, 0.50f, 0.004f, 48, 5);
        for (int k = 0; k < 8; ++k) {
            const float a = kTau * static_cast<float>(k) / 8.0f + 0.2f;
            const Vec3 d = right * std::cos(a) + y * std::sin(a);
            m.stuff = kWood;
            m.lathe(hub, d, {{0.011f, 0.06f}, {0.017f, 0.16f}, {0.011f, 0.22f}, {0.018f, 0.34f}, {0.013f, 0.47f}}, 10);
            m.lathe(hub, d, {{0.011f, 0.50f}, {0.013f, 0.54f}, {0.019f, 0.60f}, {0.016f, 0.65f}, {0.0f, 0.665f}}, 10);
        }
        m.joint = kStill;
    }

    // ---- the mast, the boom and what holds them up
    m.stuff = kCarbon;
    m.own = 0;
    m.surface(18, 16, [](float u, float v) { const float a = kTau * u, w = lerp(1.0f, 0.5f, v * v); return Vec3{0.13f * w * std::cos(a), lerp(1.7f, kMastTop, v), kMastZ + 0.24f * w * std::sin(a)}; }, plain);
    m.stuff = kNeon;
    m.own = kAmber;
    m.lathe({0.0f, kMastTop, kMastZ}, {0.0f, 1.0f, 0.0f}, {{0.07f, 0.0f}, {0.07f, 0.16f}, {0.0f, 0.20f}}, 12);
    m.own = 0;
    m.stuff = kCarbon;
    const float shroud[] = {12.0f, 21.5f};
    for (const float y : shroud) m.tube({{-1.5f, y, kMastZ + 0.35f}, {0.0f, y + 0.12f, kMastZ}, {1.5f, y, kMastZ + 0.35f}}, 0.045f, 8);
    m.stuff = kRope;
    for (const float side : {-1.0f, 1.0f}) {
        const Vec3 chain{side * (halfBeam(along(-1.9f)) - 0.1f), deckY(along(-1.9f)), -1.9f};
        m.wire(chain, {side * 1.5f, shroud[0], kMastZ + 0.35f}, 0.012f);
        m.wire({side * 1.5f, shroud[0], kMastZ + 0.35f}, {side * 1.5f, shroud[1], kMastZ + 0.35f}, 0.010f);
        m.wire({side * 1.5f, shroud[1], kMastZ + 0.35f}, {0.0f, kMastTop - 1.5f, kMastZ}, 0.010f);
        m.wire(chain + Vec3{0.0f, 0.0f, 0.3f}, {0.0f, shroud[0], kMastZ}, 0.010f);
        m.wire({side * 1.9f, deckY(1.0f), 13.8f}, {0.0f, kMastTop, kMastZ}, 0.010f);
    }
    const Vec3 tackIn{0.0f, 2.35f, -13.6f}, headIn{0.0f, 27.5f, kMastZ - 0.25f}, tackOut{0.0f, 2.55f, -17.45f}, headOut{0.0f, 33.2f, kMastZ - 0.2f};
    m.wire(tackIn, headIn, 0.014f);
    m.wire(tackOut, headOut, 0.012f);
    // The old open scanner, turning over the house.
    m.stuff = kSteel;
    m.tube({{0.0f, 2.55f, 4.2f}, {0.0f, 3.02f, 4.2f}}, 0.035f, 8);
    m.joint = kScanner;
    m.surface(14, 3, [](float u, float v) { const float a = 2.0f * u - 1.0f; return Vec3{0.55f * a, 3.05f + 0.17f * v, 4.2f + 0.12f * a * a - 0.05f * std::sin(kPi * v)}; }, plain);
    m.joint = kBoom;
    m.stuff = kCarbon;
    m.surface(12, 8, [](float u, float v) { const float a = kTau * u, w = lerp(0.8f, 1.0f, std::sin(kPi * v)); return Vec3{0.11f * w * std::cos(a), kBoomY + 0.16f * w * std::sin(a), lerp(kMastZ + 0.2f, 8.3f, v)}; }, plain);
    m.stuff = kNeon;
    m.own = kCyan;
    m.tube({{0.0f, kBoomY - 0.17f, kMastZ + 0.6f}, {0.0f, kBoomY - 0.17f, 8.1f}}, 0.012f, 5, true);
    m.own = 0;
    m.joint = kStill;
    m.into(hull_);

    // ---- the sails: flat in their own plane, bellied by the shader to whichever side the wind is not
    Maker s;
    s.stuff = kSail;
    s.joint = kBoom;
    s.own = 0;
    const float foot = 10.3f, hoist = kMastTop - 0.7f - (kBoomY + 0.25f);
    s.surface(24, 48, [&](float u, float v) {
        const float wide = foot * ((1.0f - v) * 0.80f + 0.20f + 0.10f * std::sin(kPi * v));
        return Vec3{0.0f, kBoomY + 0.25f + hoist * v, kMastZ + 0.26f + wide * u};
    }, [&](Vec3 p, float, float) { return Vec2{p.z - kMastZ - 0.26f, p.y - kBoomY - 0.25f}; }, {}, [&](float u, float v) {
        return static_cast<int>(255.0f * (0.95f * 4.0f * u * (1.0f - u) * (0.35f + 0.65f * std::sin(kPi * std::min(v + 0.12f, 1.0f))) + 1.6f * u * v) / 6.0f);
    });
    s.joint = kJib;
    struct Head { Vec3 tack, head; float foot, leech; int own; };
    for (const Head& h : {Head{tackIn, headIn, 8.7f, 0.04f, 1}, Head{tackOut, headOut, 7.6f, 0.05f, 2}})
        s.surface(20, 40, [&](float u, float v) {
            const Vec3 stay = lerp(h.tack + Vec3{0.0f, 0.45f, 0.0f}, h.head - Vec3{0.0f, 0.5f, 0.0f}, v);
            return Vec3{0.0f, stay.y + (h.own == 1 ? 0.25f : 1.2f) * u * (1.0f - v), stay.z + (h.foot * (1.0f - v) + 0.15f) * u};
        }, [&](Vec3 p, float u, float v) { return Vec2{(h.foot * (1.0f - v) + 0.15f) * u, p.y - h.tack.y}; }, [&](Vec3, float, float) { return h.own; }, [&](float u, float v) {
            return static_cast<int>(255.0f * (h.foot * (1.0f - v) * (0.20f * u + 0.16f * 4.0f * u * (1.0f - u)) + 1.0f * u * v) / 6.0f);
        });
    s.into(sails_);

    // ---- the captain: a long coat, a cap, and a visor that glows; his place moves with the wheel he has
    Maker c;
    c.joint = kCaptain;
    c.stuff = kCoat;
    const Vec3 up{0.0f, 1.0f, 0.0f}, stand{0.0f, kSole, 9.72f};
    for (const float side : {-1.0f, 1.0f}) {
        c.lathe(stand + Vec3{0.11f * side, 0.0f, 0.0f}, up, {{0.0f, 0.0f}, {0.075f, 0.0f}, {0.07f, 0.35f}, {0.09f, 0.9f}}, 12);
        c.tube({stand + Vec3{0.21f * side, 1.43f, 0.0f}, stand + Vec3{0.31f * side, 1.20f, -0.16f}, stand + Vec3{0.29f * side, 1.22f, -0.50f}, stand + Vec3{0.33f * side, 1.36f, -0.71f}}, 0.052f, 10);
    }
    c.lathe(stand, up, {{0.27f, 0.42f}, {0.20f, 0.95f}, {0.19f, 1.10f}, {0.235f, 1.38f}, {0.17f, 1.49f}, {0.075f, 1.53f}, {0.07f, 1.58f}}, 18);
    c.stuff = kLeather;
    c.lathe(stand + Vec3{0.0f, 1.55f, -0.01f}, up, {{0.06f, 0.0f}, {0.095f, 0.06f}, {0.10f, 0.13f}, {0.095f, 0.20f}}, 16);
    c.stuff = kCoat;
    c.lathe(stand + Vec3{0.0f, 1.74f, -0.01f}, up, {{0.104f, 0.0f}, {0.107f, 0.05f}, {0.135f, 0.09f}, {0.12f, 0.12f}, {0.0f, 0.13f}}, 18);
    c.stuff = kNeon;
    c.own = kCyan;
    c.tube({stand + Vec3{-0.088f, 1.695f, -0.055f}, stand + Vec3{-0.05f, 1.695f, -0.102f}, stand + Vec3{0.05f, 1.695f, -0.102f}, stand + Vec3{0.088f, 1.695f, -0.055f}}, 0.014f, 6);
    c.into(man_);
}

bool Yacht::start() {
    program_ = wormProgram(kYachtVert, kYachtFrag, "yacht");
    if (!program_) return false;
    build();
    drops_.resize(12000);
    glGenVertexArrays(1, &sprayVao_);
    glGenBuffers(1, &sprayVbo_);
    glBindVertexArray(sprayVao_);
    glBindBuffer(GL_ARRAY_BUFFER, sprayVbo_);
    for (GLuint k = 0; k < 3; ++k) {
        glEnableVertexAttribArray(k);
        glVertexAttribPointer(k, 4, GL_FLOAT, GL_FALSE, sizeof(worm::Spray::Drop), reinterpret_cast<const void*>(static_cast<std::uintptr_t>(k * 16)));
        glVertexAttribDivisor(k, 1);
    }
    glBindVertexArray(0);
    return true;
}

void Yacht::stop() {
    hull_.destroy();
    sails_.destroy();
    man_.destroy();
}

void Yacht::put(Vec3 at, float yaw, float hold) {
    x_ = static_cast<double>(at.x);
    z_ = static_cast<double>(at.z);
    yaw_ = yaw;
    hold_ = hold;
    v_ = 24.0f;
    power_ = 0.75f;
    rate_ = rudder_ = roll_ = pitch_ = slope_ = heel_ = vy_ = 0.0f;
    y_ = -1e9f;   // (on the water, wherever that is)
    for (float& w : wet_) w = -1.0f;
    wake_.clear();
    for (auto& d : drops_) d = {};
}

Vec3 Yacht::helmEye() const { return {kWheelAt.x * std::clamp(tack_ * 1.25f, -1.0f, 1.0f), kSole + 1.76f, 9.72f}; }

void Yacht::step(float whole, WormScene& scene, const Helm& helm, bool alone) {
    const int steps = std::max(static_cast<int>(std::ceil(whole / 0.04f)), 1);
    const float dt = whole / static_cast<float>(steps);
    for (int n = 0; n < steps && dt > 0.0f; ++n) {
        const Vec2 at{static_cast<float>(x_), static_cast<float>(z_)};
        const Vec2 f{std::sin(yaw_), std::cos(yaw_)};
        float turn = helm.rudder, more = helm.power;
        bool boost = helm.boost;
        hold_ = std::max(hold_ - dt, 0.0f);
        if (alone) {
            // Round where the first worm stands in the sea, some way off; off every other, too.
            boost = false;
            const float r = std::max(length(at), 1.0f);
            const Vec2 o = at * (1.0f / r), round = dot(f, Vec2{o.y, -o.x}) >= 0.0f ? Vec2{o.y, -o.x} : Vec2{-o.y, o.x};
            Vec2 want = hold_ > 0.0f ? f : round + o * std::clamp((3100.0f - r) / 900.0f, -2.0f, 2.0f);
            for (const worm::Contact& c : scene.contacts()) {
                const Vec2 d = at - Vec2{c.at.x, c.at.z};
                const float far_ = std::max(length(d), 1.0f), least = std::max(c.radius, c.boil > 0.0f ? 1000.0f : 0.0f) + 900.0f;
                if (far_ < least + 900.0f) want = want + d * (3.0f * std::clamp((least + 900.0f - far_) / 900.0f, 0.0f, 1.5f) * (1.0f / far_));
            }
            want = normalize(want);
            const float off = std::atan2(want.x * f.y - want.y * f.x, dot(want, f));   // (to port above 0)
            turn = std::clamp(-off * 2.2f - rate_ * 2.0f, -0.6f, 0.6f);
            more = std::clamp((0.75f - power_) * 4.0f, -1.0f, 1.0f);
        }
        rudder_ += (turn - rudder_) * (1.0f - std::exp(-dt * 3.0f));
        power_ = std::clamp(power_ + more * 0.30f * dt, 0.0f, 1.0f);
        // The sails and the jets under the sails' foot push, the water and the air hold back: once the foils carry her there is little of her left in it.
        const float lift = smoothstep(7.0f, 13.0f, v_);
        const float push = 3.4f * power_ + (boost ? 5.5f : 0.0f), hold = v_ * std::abs(v_) * lerp(0.0120f, 0.0031f, lift) + 0.02f * v_;
        v_ = std::max(v_ + (push - hold - 0.9f * std::abs(rate_) * v_ * 0.25f) * dt, 0.0f);
        // Turned by the rudder: no tighter than the foils can hold (0.8 g).
        const float tight = std::min(0.50f, 7.8f / std::max(v_, 3.0f));
        rate_ += (-rudder_ * tight * smoothstep(0.3f, 4.0f, v_) - rate_) * (1.0f - std::exp(-dt * 1.6f));
        yaw_ += rate_ * dt;
        x_ += static_cast<double>(std::sin(yaw_) * v_ * dt);
        z_ += static_cast<double>(std::cos(yaw_) * v_ * dt);
        // What comes up out of the sea, or stands in it, shoves her aside.
        for (const worm::Contact& c : scene.contacts()) {
            if (c.radius <= 0.0f) continue;
            const Vec2 d{static_cast<float>(x_) - c.at.x, static_cast<float>(z_) - c.at.z};
            const float far_ = std::max(length(d), 1.0f), least = 1.22f * c.radius + 25.0f;
            if (far_ < least) {
                const float by = std::min(least - far_, 90.0f * dt);
                x_ += static_cast<double>(d.x / far_ * by);
                z_ += static_cast<double>(d.y / far_ * by);
                v_ *= std::exp(-dt * 0.8f);
            }
        }
        // She rides on the water under her foils, over the small of it.
        auto sea = [&](float fore, float side) { return scene.seaAt({static_cast<float>(x_) + std::sin(yaw_) * fore - std::cos(yaw_) * side, static_cast<float>(z_) + std::cos(yaw_) * fore + std::sin(yaw_) * side}); };
        // She goes over it: heave and slope are the water's own, with nothing left behind to bury her bow; and where it humps up
        // under some part of her more sharply than her length can lie along, she is carried over the hump.
        const float front = sea(14.0f, 0.0f), rear = sea(-14.0f, 0.0f), port = sea(0.0f, -9.0f), star = sea(0.0f, 9.0f), level_ = 0.25f * (front + rear + port + star);
        const float along_ = (front - rear) / 28.0f, across_ = (star - port) / 18.0f;
        float hump = 0.0f;
        for (const float fore : {15.0f, 7.5f, 0.0f, -7.5f, -14.0f})
            for (const float side : {-3.5f, 0.0f, 3.5f}) hump = std::max(hump, sea(fore, side) - (level_ + along_ * fore + across_ * side));
        // Her foils hold her just clear of flat water and she follows the swell loosely, so that the crests slap her belly; but
        // never so deep that the sea could stand over her deck or in her cockpit.
        const float want = level_ + 1.6f * lift, least = level_ + hump + 0.45f * lift - 0.2f * (1.0f - lift);
        if (y_ < -1e8f) {   // just put there: but she has been sailing for long, round the same way, and the water shows it
            y_ = want;
            const float round_ = std::max(length(at), 1.0f), from = std::atan2(at.x, at.y);
            for (int i = 46; i >= 1; --i) {
                const float back = from - 30.0f * static_cast<float>(i) / round_;
                wake_.push_back({Vec2{std::sin(back), std::cos(back)} * round_, scene.clock - static_cast<double>(i) * 30.0 / static_cast<double>(v_), 1.0f});
            }
            clock_ = scene.clock;
        }
        // (when the film jumps to another moment, her wake comes along as old as it was)
        if (const double jumped = scene.clock - clock_; std::abs(jumped) > static_cast<double>(whole) + 1.0) {
            for (Mark& m : wake_) m.born += jumped;
        }
        clock_ = scene.clock;
        vy_ += ((want - y_) * 5.5f - vy_ * 2.2f) * dt;
        y_ += vy_ * dt;
        if (y_ < least) y_ = least, vy_ = std::max(vy_, 0.0f);
        slope_ = std::atan(along_);
        heel_ = -std::atan(across_);
        const float ease = 1.0f - std::exp(-dt * 1.8f);
        pitch_ += (0.018f * lift + (boost ? 0.012f : 0.0f) - pitch_) * ease;
        // Into the turn, as foils bank; and a little to leeward on the straight.
        const Vec2 wind{7.0f, 3.0f}, over = wind - f * v_;
        const float from = over.x * std::cos(yaw_) - over.y * std::sin(yaw_);   // the wind over her deck: above 0 it blows to port
        const float lee = from >= 0.0f ? -1.0f : 1.0f;                            // where the sails go: -1 to port
        tack_ += (-lee - tack_) * (1.0f - std::exp(-dt * 0.9f));                 // the captain stands to windward
        const float bank = std::clamp(-rate_ * v_ / 9.81f, -0.8f, 0.8f) * 0.38f * lift - 0.035f * tack_;
        roll_ += (bank - roll_) * ease;
        spin_ += dt;
        // Her wake.
        const Vec2 now{static_cast<float>(x_), static_cast<float>(z_)};
        if (wake_.empty() || length(now - wake_.back().at) > 30.0f) {
            wake_.push_back({now, scene.clock, smoothstep(2.0f, 14.0f, v_)});
            if (wake_.size() > 47) wake_.erase(wake_.begin());
        }
    }
    const float cp = std::cos(pitch_ + slope_), sp = std::sin(pitch_ + slope_), cr = std::cos(roll_ + heel_), sr = std::sin(roll_ + heel_);
    const Vec3 fore{std::sin(yaw_) * cp, sp, std::cos(yaw_) * cp}, level = normalize(cross(fore, Vec3{0.0f, 1.0f, 0.0f})), high = cross(level, fore);
    turned_.x = level * cr - high * sr;
    turned_.y = high * cr + level * sr;
    turned_.z = fore * -1.0f;

    // The sheets of water where the foils go through it.
    const float clockNow = static_cast<float>(scene.clock), fast = smoothstep(6.0f, 30.0f, v_);
    owed_ += whole * 260.0f * fast;
    for (; owed_ >= 1.0f; owed_ -= 1.0f) {
        static const Vec2 foils[4] = {{-3.3f, -0.9f}, {3.3f, -0.9f}, {0.0f, 1.2f}, {0.0f, 12.8f}};
        const Vec2 p = foils[rng_.range(0, 3)];
        const float a = rng_.unit(), b = rng_.unit(), c = rng_.unit(), side = p.x == 0.0f ? (c < 0.5f ? -1.0f : 1.0f) : (p.x < 0.0f ? -1.0f : 1.0f);
        const Vec3 flatX = normalize(Vec3{turned_.x.x, 0.0f, turned_.x.z}), flatF{std::sin(yaw_), 0.0f, std::cos(yaw_)};
        Vec3 at = where() + flatX * p.x - flatF * p.y;
        at.y = scene.seaAt({at.x, at.z}) + 0.1f;
        worm::Spray::Drop d;
        d.at = at;
        d.go = flatX * (side * (1.0f + 4.0f * a) * (0.4f + fast)) + flatF * (v_ * (0.10f + 0.35f * b)) + Vec3{0.0f, (1.5f + 4.5f * b * a) * (0.4f + fast), 0.0f};
        d.size = 0.10f + 0.28f * c;
        d.fall = 8.0f + 14.0f * a;
        d.life = 0.7f + 1.1f * b;
        d.born = clockNow - whole * rng_.unit();
        d.own = rng_.unit();
        d.spare = 1.0f;
        drops_[next_] = d;
        next_ = (next_ + 1) % drops_.size();
    }
    // Where her body meets the sea it is flung out from under her: a burst as she strikes, and sheets for as long as she cuts it.
    static const float rows[6] = {-11.0f, -7.0f, -3.0f, 1.0f, 5.0f, 9.0f};
    for (int i = 0; i < kTouch && whole > 0.0f; ++i) {
        const float z = rows[i / 3], side = static_cast<float>(i % 3 - 1), s = along(z);
        const Vec3 belly = where() + turned_.apply({side * 0.6f * halfBeam(s), keelY(s) + 0.25f * std::abs(side), z});
        const float sea = scene.seaAt({belly.x, belly.z}), deep = sea - belly.y, before = wet_[i];
        wet_[i] = std::max(deep, -1.0f);
        if (deep <= 0.0f) continue;
        const float struck = before <= 0.0f ? std::clamp((deep - before) / whole, 0.0f, 6.0f) : 0.0f;
        owedTouch_ += std::min(deep, 1.0f) * (v_ * 3.0f + 4.0f) * whole + (before <= 0.0f ? 16.0f + struck * 30.0f + v_ * 1.5f : 0.0f);
        const Vec3 flatX = normalize(Vec3{turned_.x.x, 0.0f, turned_.x.z}), flatF{std::sin(yaw_), 0.0f, std::cos(yaw_)};
        const float big = 0.5f + std::min(struck * 0.25f + v_ / 40.0f, 1.2f);
        for (; owedTouch_ >= 1.0f; owedTouch_ -= 1.0f) {
            const float a = rng_.unit(), b = rng_.unit(), c = rng_.unit(), out = side != 0.0f ? side : (c < 0.5f ? -1.0f : 1.0f);
            worm::Spray::Drop d;
            d.at = where() + flatX * (out * halfBeam(s) * (0.9f + 0.3f * a)) - flatF * (z + 3.0f * (b - 0.5f));
            d.at.y = scene.seaAt({d.at.x, d.at.z}) + 0.2f;
            d.go = flatX * (out * (2.0f + 9.0f * a) * big) + flatF * (v_ * (0.35f + 0.35f * b)) + Vec3{0.0f, (5.0f + 13.0f * b * c) * big, 0.0f};
            d.size = (0.25f + 1.5f * c * c * c) * big;
            d.fall = 9.0f + 6.0f * a;
            d.life = 0.9f + 1.4f * b;
            d.born = clockNow - whole * rng_.unit();
            d.own = rng_.unit();
            d.spare = 1.0f;
            drops_[next_] = d;
            next_ = (next_ + 1) % drops_.size();
        }
    }
    // What the sea is told of her.
    scene.wake.clear();
    const Vec2 stern{static_cast<float>(x_) - std::sin(yaw_) * 2.0f, static_cast<float>(z_) - std::cos(yaw_) * 2.0f};
    scene.wake.push_back({stern.x, stern.y, 0.0f, smoothstep(2.0f, 14.0f, v_)});
    for (std::size_t i = wake_.size(); i-- > 0;) scene.wake.push_back({wake_[i].at.x, wake_[i].at.y, static_cast<float>(scene.clock - wake_[i].born), wake_[i].strength});
}

void Yacht::draw(const WormEye& eye, WormScene& scene, const std::function<void(unsigned, const Mat4&)>& use, int height) {
    const Vec3 rel = eye.aboard ? eye.offset : (eye.anchor - where()) + eye.head;
    const float far_ = length(rel);
    if (far_ > 60000.0f) return;   // (half a pixel of her: farther, only her trail shows)
    // From her own deck she is nearer than anything else there is: her own depths. Otherwise the world's.
    const bool close = eye.aboard;
    if (close) glClear(GL_DEPTH_BUFFER_BIT);
    const Mat4 turn = close ? mat4Frustum(eye.left, eye.right, eye.down, eye.up, std::max(0.08f, (far_ - 45.0f) * 0.5f), far_ + 120.0f) * mat4View(eye.basis, {0.0f, 0.0f, 0.0f})
                            : mat4Frustum(eye.left, eye.right, eye.down, eye.up, nearOf(eye), 420000.0f) * mat4View(eye.basis, {0.0f, 0.0f, 0.0f});
    use(program_, turn);
    auto loc = [&](const char* n) { return glGetUniformLocation(program_, n); };
    Mat4 place;
    const Vec3 at = where();
    place.m[0] = turned_.x.x; place.m[1] = turned_.x.y; place.m[2] = turned_.x.z;
    place.m[4] = turned_.y.x; place.m[5] = turned_.y.y; place.m[6] = turned_.y.z;
    place.m[8] = turned_.z.x; place.m[9] = turned_.z.y; place.m[10] = turned_.z.z;
    glUniformMatrix4fv(loc("uPlace"), 1, GL_FALSE, place.m);
    glUniform3f(loc("uRel"), rel.x, rel.y, rel.z);
    glUniform3f(loc("uYachtAt"), at.x, at.y, at.z);
    glUniform1f(loc("uPixel"), (eye.up - eye.down) / static_cast<float>(std::max(height, 1)));
    Mat4 j[kJoints];
    const Vec3 up{0.0f, 1.0f, 0.0f}, aft{0.0f, 0.0f, 1.0f};
    j[kWheelPort] = about({-kWheelAt.x, kWheelAt.y, kWheelAt.z}, aft, -rudder_ * 2.4f);
    j[kWheelStar] = about(kWheelAt, aft, -rudder_ * 2.4f);
    j[kRudder] = about({0.0f, 0.0f, 12.5f}, up, rudder_ * 0.25f);
    j[kBoom] = about({0.0f, 0.0f, kMastZ}, up, -tack_ * 0.20f);
    j[kScanner] = about({0.0f, 0.0f, 4.2f}, up, spin_ * 1.1f);
    j[kCaptain].m[12] = helmEye().x;
    glUniformMatrix4fv(loc("uJoint"), kJoints, GL_FALSE, j[0].m);
    glUniform1f(loc("uBelly"), -tack_ * 6.0f);
    const float heading = std::atan2(std::sin(-yaw_), std::cos(-yaw_)) / kTau + 0.5f;
    glUniform3f(loc("uDial"), std::clamp(v_ / 60.0f, 0.0f, 1.0f), heading, power_);
    // The worms on the tube: ahead is up, ten kilometres to its edge.
    Vec4 blip[16] = {};
    int blips = 0;
    const Vec2 f{std::sin(yaw_), std::cos(yaw_)};
    for (const worm::Contact& c : scene.contacts()) {
        const Vec2 d{(c.at.x - at.x) / 10000.0f, (c.at.z - at.z) / 10000.0f};
        if (blips < 16) blip[blips++] = {-(d.x * f.y - d.y * f.x), dot(d, f), std::max(c.radius, 250.0f) / 10000.0f, std::max(c.foam, c.boil)};
    }
    glUniform1i(loc("uBlips"), blips);
    glUniform4fv(loc("uBlip"), 16, &blip[0].x);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    hull_.draw();
    if (captain) man_.draw();
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    sails_.draw();
    if (far_ < 5000.0f) {
        use(scene.sprayProgram(), turn);
        glUniform3f(glGetUniformLocation(scene.sprayProgram(), "uAnchor"), at.x, at.y, at.z);   // (the eye from her, as for the rest of her)
        glUniform3f(glGetUniformLocation(scene.sprayProgram(), "uHead"), rel.x, rel.y, rel.z);
        glBindBuffer(GL_ARRAY_BUFFER, sprayVbo_);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(drops_.size() * sizeof(worm::Spray::Drop)), drops_.data(), GL_STREAM_DRAW);
        glBindVertexArray(sprayVao_);
        glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, static_cast<GLsizei>(drops_.size()));
        glBindVertexArray(0);
    }
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}
