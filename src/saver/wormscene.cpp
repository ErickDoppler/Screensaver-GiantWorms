#include "wormscene.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include "core/log.hpp"
#include "gfx/gl.hpp"
#include "shaders_gen.hpp"

using namespace mc;
namespace worm = mc::world::worm;

namespace {

#include "wormview_shaders.inc"

constexpr int kHits = 16;

GLuint compile(GLenum type, const std::string& src, const char* name) {
    GLuint s = glCreateShader(type);
    const char* p = src.c_str();
    glShaderSource(s, 1, &p, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[4096];
        glGetShaderInfoLog(s, sizeof(log), nullptr, log);
        logMessage("worms: %s: %s", name, log);
        return 0;
    }
    return s;
}
GLuint program(const char* vert, const char* frag, const char* name) {
    const std::string head = "#version 330 core\n", lib = shaders::worm_skin_glsl;
    const GLuint v = compile(GL_VERTEX_SHADER, head + "#define WORM_VERTEX\n" + lib + kCommon + vert, name), f = compile(GL_FRAGMENT_SHADER, head + "#define WORM_FRAGMENT\n" + lib + kCommon + frag, name);
    if (!v || !f) return 0;
    GLuint p = glCreateProgram();
    glAttachShader(p, v);
    glAttachShader(p, f);
    glLinkProgram(p);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[4096];
        glGetProgramInfoLog(p, sizeof(log), nullptr, log);
        logMessage("worms: %s: %s", name, log);
        return 0;
    }
    return p;
}

void attribute(GLuint slot, GLint n, GLsizei stride, std::size_t off) {
    glEnableVertexAttribArray(slot);
    glVertexAttribPointer(slot, n, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<const void*>(off));
    glVertexAttribDivisor(slot, 1);
}

// The first of its great rises by which the whole of it has come after it.
worm::Leap greatLeap(worm::Track& track, const worm::Build& b) {
    worm::Leap l = track.leap(static_cast<double>(b.length) + 20000.0);
    while (l.top < 13500.0f) l = track.leap(l.to + 1.0);
    return l;
}

}  // namespace

unsigned wormProgram(const char* vert, const char* frag, const char* name) { return program(vert, frag, name); }

float nearOf(const WormEye& e) { return e.aboard ? 4.0f : std::clamp(std::max(e.at.y, 20.0f) * 0.25f, 6.0f, 60.0f); }

// (the same as seaHeight in wormview_shaders.inc)
float WormScene::seaAt(Vec2 p) const {
    const float t = static_cast<float>(calm_), R = worms.front()->build.radius;
    float h = 5.0f * std::sin(p.x * 0.0093f + p.y * 0.0051f - t * 0.32f) + 3.5f * std::sin(p.x * -0.0071f + p.y * 0.0128f - t * 0.379f + 1.7f) + 2.2f * std::sin(p.x * 0.0230f - p.y * 0.0120f - t * 0.505f + 4.0f);
    for (const worm::Contact& k : hits_) {
        const Vec2 d{p.x - k.at.x, p.y - k.at.z};
        const float flat = std::hypot(k.way.x, k.way.z), longer = std::min(1.0f / std::max(std::abs(k.way.y), 0.01f), 3.0f);
        const Vec2 lean = flat > 1e-3f ? Vec2{k.way.x, k.way.z} * (std::sqrt(1.0f - 1.0f / longer) / flat) : Vec2{0.0f, 0.0f};
        const float m = length(d - lean * dot(d, lean));
        if (m > 16000.0f) continue;
        h += k.dome * 0.26f * R * std::exp(-m * m / (0.9f * R * R));
        if (k.age <= 0.0f) continue;
        const float x = (m - 1.10f * k.radius) / (0.16f * R), front = 24.0f * k.age + k.radius;
        h += 0.055f * R * k.foam * smoothstep(0.0f, 6.0f, k.age) * std::exp(-x * x) * smoothstep(0.0f, 1.0f, k.radius);
        h += (34.0f * std::exp(-k.age / 110.0f) * smoothstep(0.0f, 12.0f, k.age) + 4.0f * k.foam) * (0.35f + 0.65f * std::exp(-m / 4000.0f)) * (1.0f - smoothstep(front - 900.0f, front + 900.0f, m)) * smoothstep(0.5f * k.radius, 1.3f * k.radius + 50.0f, m) * std::sin(m * 0.0065f - k.age * 0.2525f);
    }
    return h;
}

bool WormScene::start() {
    skin_ = program(kWormVert, kWormFrag, "worm");
    drip_ = program(kDripVert, kDripFrag, "strings");
    spray_ = program(kSprayVert, kSprayFrag, "spray");
    sea_ = program(kSeaVert, kSeaFrag, "sea");
    sky_ = program(kSkyVert, kSkyFrag, "sky");
    if (!skin_ || !drip_ || !spray_ || !sea_ || !sky_) return false;
    glGenVertexArrays(1, &none_);
    glGenVertexArrays(1, &sprayVao_);
    glGenBuffers(1, &sprayVbo_);
    glBindVertexArray(sprayVao_);
    glBindBuffer(GL_ARRAY_BUFFER, sprayVbo_);
    for (GLuint k = 0; k < 3; ++k) attribute(k, 4, sizeof(worm::Spray::Drop), k * 16);
    glBindVertexArray(0);
    // The sea: rings round the eye, each a little wider than the last, out to the horizon.
    std::vector<Vec2> at;
    std::vector<std::uint32_t> index;
    constexpr int kRound = 420;
    int rings = 0;
    for (float r = 0.0f; r < 360000.0f; r = r < 12.0f ? r + 4.0f : r * 1.022f, ++rings)
        for (int i = 0; i < kRound; ++i) at.push_back({r * std::cos(kTau * static_cast<float>(i) / kRound), r * std::sin(kTau * static_cast<float>(i) / kRound)});
    for (int j = 0; j + 1 < rings; ++j)
        for (int i = 0; i < kRound; ++i) {
            const auto a = static_cast<std::uint32_t>(j * kRound + i), b = static_cast<std::uint32_t>(j * kRound + (i + 1) % kRound);
            index.insert(index.end(), {a, b, a + kRound, b, b + kRound, a + kRound});
        }
    const gfx::Attribute layout[] = {{0, 2, GL_FLOAT, false, 0}};
    water_.create(at.data(), at.size() * sizeof(Vec2), index.data(), index.size(), layout, 1, sizeof(Vec2));
    return true;
}

void WormScene::stop() {
    worms.clear();
    water_.destroy();
}

void WormScene::load(std::uint32_t seed, int others) {
    for (auto& w : worms) {
        w->mesh.destroy();
        glDeleteVertexArrays(1, &w->dripVao);
        glDeleteBuffers(1, &w->dripVbo);
    }
    worms.clear();
    const double speed = static_cast<double>(worm::kSpeed);
    // What a worm takes up from a while before the clock starts to half an hour after it.
    auto taken = [&](WormActor& w) {
        std::vector<Vec3> p;
        for (double u = w.start - 150.0 * speed - static_cast<double>(w.build.length); u < w.start + 1500.0 * speed; u += 700.0)
            if (const Vec3 c = w.track->at(u); c.y > -2500.0f) p.push_back(c);
        return p;
    };
    std::vector<Vec3> full;
    for (int i = 0; i <= others; ++i) {
        auto w = std::make_unique<WormActor>();
        const std::uint32_t own = seed + static_cast<std::uint32_t>(i) * 3u;   // (so that no two beside each other are of one colour)
        w->build = worm::build(own, 120000.0f, 1000.0f, i == 0 ? 1.0f : 0.5f);
        Rng rng(hashCombine(own, tag("PACK")));
        worm::Track first(own, 1.0f);
        const worm::Leap l = greatLeap(first, w->build);
        const Vec3 rise = first.at(l.rise);
        std::vector<Vec3> mine;
        if (i == 0) {
            leap = l;
            w->track = std::make_unique<worm::Track>(own, 1.0f, Vec3{-rise.x, 0.0f, -rise.z});
            w->start = l.rise;
            mine = taken(*w);
        } else {
            float best = -1.0f;
            for (int k = 0; k < 60 && best < 4200.0f; ++k) {
                const float a = kTau * rng.unit(), r = 9000.0f + 500.0f * static_cast<float>(k) + 7000.0f * rng.unit();
                WormActor t;
                t.build.length = w->build.length;
                t.track = std::make_unique<worm::Track>(own, 1.0f, Vec3{r * std::cos(a) - rise.x, 0.0f, r * std::sin(a) - rise.z});
                t.start = l.rise + speed * (40.0 + 380.0 * static_cast<double>(rng.unit()));
                std::vector<Vec3> p = taken(t);
                float clear = 1e9f;
                for (const Vec3& c : p)
                    for (const Vec3& f : full) clear = std::min(clear, length(c - f));
                if (clear <= best) continue;
                best = clear;
                w->track = std::move(t.track);
                w->start = t.start;
                mine = std::move(p);
            }
            logMessage("worms: %s stays %.1f km clear of the others", w->build.look.name, static_cast<double>(best) * 0.001);
        }
        full.insert(full.end(), mine.begin(), mine.end());
        const gfx::Attribute layout[] = {{0, 3, GL_FLOAT, false, offsetof(worm::Vertex, at)}, {1, 3, GL_FLOAT, false, offsetof(worm::Vertex, normal)},
                                         {2, 2, GL_FLOAT, false, offsetof(worm::Vertex, uv)}, {3, 4, GL_UNSIGNED_BYTE, false, offsetof(worm::Vertex, kind)}};
        w->mesh.create(w->build.vertices.data(), w->build.vertices.size() * sizeof(worm::Vertex), w->build.indices.data(), w->build.indices.size(), layout, 4, sizeof(worm::Vertex));
        w->build.vertices = {};
        w->build.indices = {};
        glGenVertexArrays(1, &w->dripVao);
        glGenBuffers(1, &w->dripVbo);
        glBindVertexArray(w->dripVao);
        glBindBuffer(GL_ARRAY_BUFFER, w->dripVbo);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(w->build.drips.size() * sizeof(worm::Drip)), w->build.drips.data(), GL_STATIC_DRAW);
        attribute(0, 3, sizeof(worm::Drip), offsetof(worm::Drip, at));
        attribute(1, 3, sizeof(worm::Drip), offsetof(worm::Drip, normal));
        attribute(2, 3, sizeof(worm::Drip), offsetof(worm::Drip, size));
        glBindVertexArray(0);
        worms.push_back(std::move(w));
    }
}

void WormScene::touch(Vec3 eye) {
    hits_.clear();
    for (auto& w : worms) worm::contacts(w->build, *w->track, w->at(clock), hits_);
    std::sort(hits_.begin(), hits_.end(), [&](const worm::Contact& a, const worm::Contact& b) { return length(a.at - eye) < length(b.at - eye); });
    if (hits_.size() > kHits) hits_.resize(kHits);
}

void WormScene::jump(double to, Vec3 eye) {
    drops_.clear();
    for (clock = to - 45.0; clock < to; clock += 0.5) {
        touch(eye);
        drops_.emit(hits_, worms.front()->build.radius, static_cast<float>(clock), 0.5f);
    }
    clock = calm_ = to;
    touch(eye);
}

void WormScene::advance(float real, Vec3 eye, float rate) {
    const float dt = real * rate;
    calm_ += static_cast<double>(real);
    clock += static_cast<double>(dt);
    touch(eye);
    if (dt > 0.0f) drops_.emit(hits_, worms.front()->build.radius, static_cast<float>(clock), dt);
}

WormEye eyeOf(const WormCamera& c, float aspect) {
    const Vec3 f = normalize(c.at - c.eye), sx = normalize(cross(f, c.up));
    const float tanY = std::tan(c.fov * kPi / 360.0f);
    WormEye e;
    e.basis.x = sx;
    e.basis.y = cross(sx, f);
    e.basis.z = f * -1.0f;
    e.at = e.anchor = c.eye;
    e.left = -tanY * aspect;
    e.right = tanY * aspect;
    e.down = -tanY;
    e.up = tanY;
    return e;
}

Mat4 viewOf(const WormEye& e) {
    return mat4Frustum(e.left, e.right, e.down, e.up, nearOf(e), 420000.0f) * mat4View(e.basis, {0.0f, 0.0f, 0.0f});   // (where the eye is, project() in the shaders takes off)
}

void WormScene::draw(const WormCamera& c, int w, int h, float jaw, float fade) {
    prepare(jaw);
    drawEye(eyeOf(c, static_cast<float>(w) / static_cast<float>(std::max(h, 1))), w, h, fade);
}

void WormScene::prepare(float jaw) {
    poses_.clear();
    jaws_.clear();
    joints_.resize(worms.size());
    for (std::size_t i = 0; i < worms.size(); ++i) {
        WormActor& a = *worms[i];
        poses_.push_back(worm::pose(a.build, *a.track, a.at(clock)));
        jaws_.push_back(jaw >= 0.0f && i == 0 ? jaw : worm::jawAt(a.build, *a.track, a.at(clock)));
        worm::joints(a.build, jaws_.back(), static_cast<float>(clock), joints_[i].m);
    }
    glBindBuffer(GL_ARRAY_BUFFER, sprayVbo_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(drops_.drops.size() * sizeof(worm::Spray::Drop)), drops_.drops.data(), GL_STREAM_DRAW);
}

void WormScene::drawEye(const WormEye& e, int w, int h, float fade) {
    const Mat4 vp = viewOf(e);

    Vec4 hit[kHits] = {}, hit2[kHits] = {};
    Vec2 hit3[kHits] = {};
    for (std::size_t i = 0; i < hits_.size(); ++i) {
        const worm::Contact& k = hits_[i];
        hit[i] = {k.at.x, k.at.z, k.radius, k.foam};
        hit2[i] = {k.boil, k.age, k.dome, k.patch};
        const float flat = std::hypot(k.way.x, k.way.z), longer = std::min(1.0f / std::max(std::abs(k.way.y), 0.01f), 3.0f);
        if (flat > 1e-3f) hit3[i] = Vec2{k.way.x, k.way.z} * (std::sqrt(1.0f - 1.0f / longer) / flat);
    }

    glViewport(0, 0, w, h);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    auto use = [&](GLuint p) {
        glUseProgram(p);
        auto loc = [&](const char* n) { return glGetUniformLocation(p, n); };
        auto v3 = [&](const char* n, Vec3 v) { glUniform3f(loc(n), v.x, v.y, v.z); };
        glUniformMatrix4fv(loc("uViewProj"), 1, GL_FALSE, vp.m);
        v3("uEye", e.at);
        v3("uAnchor", e.anchor);
        v3("uHead", e.head);
        glUniform1f(loc("uTime"), static_cast<float>(clock));
        glUniform1f(loc("uCalm"), static_cast<float>(calm_));
        glUniform1f(loc("uFade"), fade);
        glUniform1i(loc("uHits"), static_cast<GLint>(hits_.size()));
        glUniform4fv(loc("uHit"), kHits, &hit[0].x);
        glUniform4fv(loc("uHit2"), kHits, &hit2[0].x);
        glUniform2fv(loc("uHit3"), kHits, &hit3[0].x);
        glUniform1f(loc("uWormR"), worms.front()->build.radius);
        glUniform1f(loc("uWormSpeed"), worm::kSpeed);
        v3("uX", e.basis.x * (0.5f * (e.right - e.left)));
        v3("uY", e.basis.y * (0.5f * (e.up - e.down)));
        v3("uZ", e.basis.x * (0.5f * (e.right + e.left)) + e.basis.y * (0.5f * (e.up + e.down)) - e.basis.z);
    };
    auto body = [&](GLuint p, std::size_t i) {
        const worm::Build& b = worms[i]->build;
        auto loc = [&](const char* n) { return glGetUniformLocation(p, n); };
        auto v3 = [&](const char* n, Vec3 v) { glUniform3f(loc(n), v.x, v.y, v.z); };
        glUniform1f(loc("uWormR"), b.radius);
        glUniform4fv(loc("uWormPoint"), worm::kSpinePoints, &poses_[i].point[0].x);
        glUniform4fv(loc("uWormUp"), worm::kSpinePoints, &poses_[i].up[0].x);
        glUniform1f(loc("uWormStep"), poses_[i].step);
        glUniformMatrix4fv(loc("uWormJoint"), worm::kJoints, GL_FALSE, joints_[i].m[0].m);
        v3("uWormDark", b.look.dark);
        v3("uWormLight", b.look.light);
        v3("uWormSheen", b.look.sheen);
        v3("uWormLamp", b.look.lamp);
        v3("uWormSeam", b.look.seam);
        v3("uWormWays", {b.look.scales, b.look.lines, b.look.rust});
        glUniform1f(loc("uWormOwn"), static_cast<float>(b.seed % 97u) / 97.0f);
        glUniform1f(loc("uWormJaw"), jaws_[i]);
        glUniform2f(loc("uWormPulse"), static_cast<float>(calm_), jaws_[i]);
    };
    use(skin_);
    for (std::size_t i = 0; i < worms.size(); ++i) {
        body(skin_, i);
        worms[i]->mesh.draw();
    }
    use(sea_);
    {
        Vec4 mine[48] = {};
        const std::size_t n = std::min<std::size_t>(wake.size(), 48);
        std::copy_n(wake.begin(), n, mine);
        glUniform1i(glGetUniformLocation(sea_, "uWakes"), static_cast<GLint>(n));
        glUniform4fv(glGetUniformLocation(sea_, "uWake"), 48, &mine[0].x);
        Vec2 low{1e9f, 1e9f}, high{-1e9f, -1e9f};
        for (std::size_t i = 0; i < n; ++i) low = {std::min(low.x, mine[i].x), std::min(low.y, mine[i].y)}, high = {std::max(high.x, mine[i].x), std::max(high.y, mine[i].y)};
        glUniform3f(glGetUniformLocation(sea_, "uWakeRound"), 0.5f * (low.x + high.x), 0.5f * (low.y + high.y), 0.5f * std::hypot(high.x - low.x, high.y - low.y) + 40.0f);
        glUniform1f(glGetUniformLocation(sea_, "uGrain"), (e.up - e.down) / static_cast<float>(std::max(h, 1)));
    }
    water_.draw();
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_FALSE);
    use(sky_);
    glBindVertexArray(none_);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glDepthFunc(GL_LESS);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    use(drip_);
    for (int mist = 1; mist >= 0; --mist) {
        glUniform1i(glGetUniformLocation(drip_, "uMist"), mist);
        for (std::size_t i = 0; i < worms.size(); ++i) {
            body(drip_, i);
            glBindVertexArray(worms[i]->dripVao);
            glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 44, static_cast<GLsizei>(worms[i]->build.drips.size()));
        }
    }
    use(spray_);
    glBindVertexArray(sprayVao_);
    glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, static_cast<GLsizei>(drops_.drops.size()));
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glBindVertexArray(0);
    if (extra) extra(e, [&](GLuint p, const Mat4& m) {
        use(p);
        glUniformMatrix4fv(glGetUniformLocation(p, "uViewProj"), 1, GL_FALSE, m.m);
    });
}
