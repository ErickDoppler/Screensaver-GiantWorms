// Giant Worms: the worms of the radioactive sea as a screen saver. A camera flies round them, near enough and slowly enough to feel how big they are.
//
//   GiantWorms            full screen (so does /s, as Windows starts a screen saver; /c and /p, its settings and its little preview, do nothing)
//   GiantWorms --window 1920x1080 [--vr|--novr] [--seed N] [--shot 0..9 | --camera 0..9] [--into seconds] [--fast] [--frames N --dump out.png] [--hidden] [--log file]
//
// F1 says what the keys are (kHelp). Left alone it is a film of ten shots; 1 to 9 stand at one place each, 0 rides along the worm without a cut; W A S D,
// Space and Ctrl take the camera over from where it is. Enter gives it back to the film; half a minute with nothing touched, to the camera it was taken from.
// J: everything ten times as fast. V: in the headset. Only Esc ends it. It is one file, and writes none.
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#include <SDL3/SDL.h>
#include <ctime>
#include <string>
#include <thread>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <iterator>
#include <string>
#include <vector>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

#include "core/log.hpp"
#include "gfx/gl.hpp"
#include "render/textpage.hpp"
#include "vr/vr.hpp"
#include "wormscene.hpp"
#include "yacht.hpp"

using namespace mc;
namespace worm = mc::world::worm;

namespace {

using mc::lerp;   // (not the C library's)

constexpr double kSpeed = static_cast<double>(worm::kSpeed);
constexpr float kFade = 1.4f;       // seconds to dark
constexpr float kFast = 10.0f;      // J
constexpr double kLast = 1400.0;    // the clock at which the worms have gone so far that others come

enum Shot { kFar, kRise, kFoot, kSkim, kEye, kMouth, kNeck, kDive, kArch, kPack, kShots };
const char* const kNames[kShots] = {"far", "rise", "foot", "skim", "eye", "mouth", "neck", "dive", "arch", "pack"};

struct Cut {
    double from;     // the clock it starts at
    float lasts;     // seconds
};

// Never standing still at either end, a little faster in between.
float glide(float t) { return 0.6f * t + 0.4f * smoothstep(0.0f, 1.0f, t); }

class Film {
public:
    explicit Film(WormScene& scene) : s_(scene) {}

    void begin() {
        WormActor& w = *s_.worms.front();
        const worm::Leap& l = s_.leap;
        const double fall = (l.fall - l.rise) / kSpeed, top = 0.5 * fall;
        // When the snout itself goes through, up and down.
        auto snout = [&](double clock) { return w.track->at(w.at(clock)).y + w.track->way(w.at(clock)).y * w.build.headLength; };
        auto solve = [&](double a, double c) {
            const bool high = snout(a) > 0.0f;
            for (int i = 0; i < 30; ++i) {
                const double m = 0.5 * (a + c);
                ((snout(m) > 0.0f) == high ? a : c) = m;
            }
            return a;
        };
        const double up = solve(-200.0, 0.0), down = solve(top, fall);
        up_ = up;
        down_ = down;
        side_ = hashUnit(hashCombine(w.build.seed, 5u)) < 0.5f ? -1.0f : 1.0f;
        // A worm with a longer way to go is met a little later in it; the clock never goes back.
        cuts_[kFar] = {up - 58.0, 34.0f};
        cuts_[kRise] = {up - 17.0, 96.0f};
        cuts_[kFoot] = {up + 128.0, 46.0f};
        cuts_[kSkim] = {std::max(up + 225.0, top - 150.0), 48.0f};
        cuts_[kEye] = {std::max(up + 280.0, top - 95.0), 40.0f};
        cuts_[kMouth] = {top - 42.0, 40.0f};
        cuts_[kNeck] = {top + 70.0, 46.0f};
        cuts_[kDive] = {down - 27.0, 84.0f};
        cuts_[kArch] = {fall + 55.0, 54.0f};
        cuts_[kPack] = {fall + 130.0, 40.0f};
    }
    const Cut& cut(int shot) const { return cuts_[shot]; }

    // The cameras that can be chosen: 1 to 9 stand at a place of the film's, and go on watching however long; 0 rides along the worm.
    WormCamera place(int k, double clock) {
        static const Shot shots[10] = {kFar, kFar, kRise, kFoot, kSkim, kEye, kMouth, kNeck, kDive, kArch};
        return k == 0 ? dolly(clock) : camera(shots[k], clock, true);
    }
    // When a place has something to see again with a new worm, and when what it watches is gone for good (the head, once it has dived).
    double opens(int k) const { return k == 4 ? up_ + 170.0 : k >= 5 && k <= 7 ? up_ + 32.0 : k == 8 ? down_ - 90.0 : cuts_[kRise].from; }
    double ends(int k) const { return k >= 5 && k <= 7 ? down_ + 45.0 : k == 8 ? down_ + 240.0 : kLast; }

    // One ride without a cut: up and down along what is out of the water, slowly round it, nearer and farther.
    WormCamera dolly(double clock) {
        WormActor& w = *s_.worms.front();
        const worm::Leap& l = s_.leap;
        const float s = static_cast<float>(clock - up_);
        const double head = std::clamp(w.at(clock) + 0.6 * static_cast<double>(w.build.headLength), l.rise, l.fall);
        const float along = 0.5f - 0.5f * std::cos(kTau * s / 260.0f), a = 0.6f + s * 0.017f, away = 3300.0f + 1000.0f * std::sin(s * 0.033f);
        const Vec3 at = w.track->at(l.rise + (head - l.rise) * static_cast<double>(along));
        WormCamera c;
        const float high = at.y + 500.0f * std::sin(s * 0.041f);
        c.eye = {at.x + std::cos(a) * away, 70.0f + 0.5f * (high + std::sqrt(high * high + 4.0e4f)), at.z + std::sin(a) * away};   // (down to the water and up again without a corner)
        c.at = {at.x, std::max(at.y, 0.0f) + 260.0f, at.z};
        c.fov = 60.0f;
        c.eye = clear(c.eye, clock, false);
        return c;
    }

    WormCamera camera(int shot, double clock, bool stay = false) {
        WormActor& w = *s_.worms.front();
        worm::Track& track = *w.track;
        const worm::Leap& l = s_.leap;
        const float L = w.build.headLength, R = w.build.radius;
        const float live = static_cast<float>(clock - cuts_[shot].from);
        // Standing: from where the shot is this far on.
        static const float kStand[kShots] = {0.60f, 0.35f, 0.50f, 0.45f, 0.40f, 0.55f, 0.50f, 0.35f, 0.60f, 0.50f};
        const float secs = stay ? kStand[shot] * cuts_[shot].lasts : live, t = std::clamp(secs / cuts_[shot].lasts, 0.0f, 1.0f), p = glide(t);
        // (before its head is out, and once that is in the sea again, a camera that goes with it waits where it comes, or went)
        const double u = w.at(stay ? std::clamp(clock, up_ + (shot == kSkim ? 170.0 : 30.0), down_ - 4.0) : clock);
        auto body = [&](Vec3 local) { return worm::onBody(track, u, local); };
        const Vec3 foot = track.at(l.rise), end = track.at(l.fall), mid = (foot + end) * 0.5f;
        auto flat = [](Vec3 v) { return normalize(Vec3{v.x, 0.0f, v.z}); };
        const Vec3 on = flat(track.way(shot == kDive ? l.fall : l.rise)), off = Vec3{on.z, 0.0f, -on.x} * side_, sky{0.0f, 1.0f, 0.0f};
        const Vec3 head = body({0.0f, 0.0f, -0.45f * L});
        WormCamera c;
        c.up = sky;
        switch (shot) {
            case kFar:   // the others far off over the sea, coming down to the water
                c.eye = off * (27000.0f - 2600.0f * p) + on * (9000.0f - 4500.0f * p) + sky * lerp(900.0f, 210.0f, p);
                c.at = foot + on * lerp(-9000.0f, 2500.0f, p) + sky * 3800.0f;
                c.fov = 44.0f;
                break;
            case kRise: {   // low on the water where it will come up: bubbles, then the head climbs out over the eye
                c.eye = foot + on * (4300.0f + 14.0f * secs) + off * (2300.0f - 14.0f * secs) + sky * (330.0f - 250.0f * smoothstep(0.0f, 60.0f, secs));
                const float out = smoothstep(8.0f, 80.0f, live);
                Vec3 want = lerp(foot + sky * 120.0f, head, 0.85f * out);
                want.y = std::max(want.y, 120.0f + 640.0f * smoothstep(12.0f, 40.0f, live));
                c.at = want;
                c.fov = 60.0f;
                break;
            }
            case kFoot: {   // at its foot, in the falling water, the eye drawn up along it
                const float a = 0.45f + 0.55f * p;
                c.eye = foot + (on * std::cos(a) + off * std::sin(a)) * (2500.0f + 500.0f * p) + sky * (42.0f + 40.0f * p);
                c.at = foot + on * (500.0f * p) + sky * lerp(420.0f, 3600.0f, smoothstep(0.15f, 1.0f, t));
                c.fov = 64.0f;
                break;
            }
            case kSkim: {   // up along its flank as over a country, lamps and blades going by
                const float z = lerp(9200.0f, 1700.0f, p), a = side_ * lerp(0.62f, 0.80f, p), r = R * lerp(1.62f, 1.50f, std::sin(p * kPi));
                const Vec3 out{std::sin(a), std::cos(a), 0.0f};
                c.eye = body(out * r + Vec3{0.0f, 0.0f, z});
                const float b = a * 0.72f;
                c.at = body(Vec3{std::sin(b), std::cos(b), 0.0f} * (1.12f * R) + Vec3{0.0f, 0.0f, z - 2500.0f});
                c.up = normalize(c.eye - body({0.0f, 0.0f, z}));
                c.fov = 66.0f;
                break;
            }
            case kEye: {   // the eye alone, and then whose it is
                Vec3 eye = w.build.eye, way = w.build.eyeOut;   // (the right one: the side it has is the one it is seen from)
                const float far_ = lerp(560.0f, 6400.0f, t * t * (0.35f + 0.65f * t));
                const Vec3 spot = eye + normalize(way + Vec3{0.35f, 0.05f, -0.35f}) * far_;
                c.eye = body(spot);
                c.at = body(lerp(eye, Vec3{0.0f, -0.1f * R, -0.48f * L}, smoothstep(0.25f, 0.95f, t)));
                c.fov = 50.0f;
                break;
            }
            case kMouth:   // before the open jaws, which come on
                c.eye = body({side_ * lerp(900.0f, 260.0f, p), lerp(-500.0f, -700.0f, p), -L - lerp(6200.0f, 1500.0f, p)});
                c.at = body({0.0f, -0.5f * R, -0.35f * L});
                c.fov = 56.0f;
                break;
            case kNeck:   // behind its crown, going over
                c.eye = body({side_ * lerp(2600.0f, 1900.0f, p), lerp(2900.0f, 2300.0f, p), lerp(5200.0f, 2100.0f, p)});
                c.at = body({0.0f, 0.2f * R, -1.1f * L});
                c.up = normalize(sky + worm::frame(track, u).up * 0.8f);
                c.fov = 58.0f;
                break;
            case kDive: {   // where it goes back in
                c.eye = end + off * (5000.0f - 10.0f * secs) + on * (2200.0f - 7.0f * secs) + sky * (190.0f - 0.8f * secs);
                const float in = smoothstep(4.0f, 44.0f, live);
                Vec3 want = lerp(head, end + sky * 900.0f, in);
                want.y = std::max(want.y, 900.0f);
                c.at = want;
                c.fov = 58.0f;
                break;
            }
            case kArch: {   // under it, both legs in the sea
                const Vec3 across = flat(Vec3{on.z, 0.0f, -on.x}) * side_;
                c.eye = mid + across * lerp(9800.0f, 3900.0f, p) - on * lerp(2600.0f, -600.0f, p) + sky * lerp(55.0f, 260.0f, p);
                const Vec3 crown = track.at(0.5 * (l.rise + l.fall));
                c.at = lerp(end + sky * 2600.0f, Vec3{crown.x, crown.y * 0.62f, crown.z}, smoothstep(0.10f, 0.95f, t));
                c.fov = 76.0f;
                break;
            }
            default:   // the pack, from far and high
                c.eye = mid + off * (-31000.0f + 2400.0f * p) + on * (-6000.0f + 5200.0f * p) + sky * lerp(2400.0f, 3300.0f, p);
                c.at = mid + on * lerp(-5000.0f, 6000.0f, p) + sky * 4200.0f;
                c.fov = 46.0f;
        }
        // Whoever flies there has a hand on the stick.
        const float sway = length(c.at - c.eye) * 0.0035f;
        c.at = c.at + Vec3{std::sin(live * 0.31f) + 0.5f * std::sin(live * 0.83f + 1.0f), 0.8f * std::sin(live * 0.27f + 2.0f) + 0.4f * std::sin(live * 0.71f), std::sin(live * 0.23f + 4.0f)} * sway;
        c.eye.y = std::max(c.eye.y, 30.0f);
        c.eye = clear(c.eye, clock, !stay && (shot == kEye || shot == kMouth));
        return c;
    }

    // Out of the way of every body (but the first one's head, where the shot is of that).
    Vec3 clear(Vec3 eye, double clock, bool close) {
        for (std::size_t i = 0; i < s_.worms.size(); ++i) {
            WormActor& w = *s_.worms[i];
            const double u = w.at(clock);
            float best = 1e9f;
            Vec3 from{0.0f, 0.0f, 0.0f};
            for (double z = close && i == 0 ? 600.0 : -static_cast<double>(w.build.headLength); z < static_cast<double>(w.build.length); z += 250.0) {
                const Vec3 c = z < 0.0 ? worm::onBody(*w.track, u, {0.0f, 0.0f, static_cast<float>(z)}) : w.track->at(u - z);
                if (const float d = length(eye - c); d < best) best = d, from = c;
            }
            const float least = 1.48f * w.build.radius;
            if (best < least) eye = from + (eye - from) * (least / std::max(best, 1.0f));
        }
        return eye;
    }

private:
    WormScene& s_;
    Cut cuts_[kShots] = {};
    float side_ = 1.0f;
    double up_ = 0.0, down_ = 0.0;   // the clock when its snout comes through the surface, and goes back
};

// The camera by hand: it has weight, so it gathers speed and loses it.
struct Hand {
    bool on = false, key[7] = {};   // W S A D up down, Shift
    Vec3 eye{0.0f, 0.0f, 0.0f}, go{0.0f, 0.0f, 0.0f}, up{0.0f, 1.0f, 0.0f};
    float yaw = 0.0f, pitch = 0.0f, fov = 60.0f, speed = 260.0f, idle = 0.0f;

    static int which(SDL_Scancode k) {
        switch (k) {
            case SDL_SCANCODE_W: return 0;
            case SDL_SCANCODE_S: return 1;
            case SDL_SCANCODE_A: return 2;
            case SDL_SCANCODE_D: return 3;
            case SDL_SCANCODE_SPACE: return 4;
            case SDL_SCANCODE_LCTRL:
            case SDL_SCANCODE_RCTRL: return 5;
            case SDL_SCANCODE_LSHIFT:
            case SDL_SCANCODE_RSHIFT: return 6;
            default: return -1;
        }
    }
    void take(const WormCamera& c) {
        const Vec3 f = normalize(c.at - c.eye);
        on = true;
        eye = c.eye;
        go = {0.0f, 0.0f, 0.0f};
        up = c.up;
        yaw = std::atan2(f.x, f.z);
        pitch = std::asin(std::clamp(f.y, -0.999f, 0.999f));
        fov = c.fov;
        idle = 0.0f;
    }
    Vec3 look() const { return {std::sin(yaw) * std::cos(pitch), std::sin(pitch), std::cos(yaw) * std::cos(pitch)}; }
    void turn(float dx, float dy) {
        const float by = 0.0016f * fov / 60.0f;
        yaw -= dx * by;
        pitch = std::clamp(pitch - dy * by, -1.50f, 1.50f);
        idle = 0.0f;
    }
    // `times` as fast; `push` is the headset's stick (right, up, forward), `gaze` where forward is.
    void fly(float dt, float times, Vec3 push, Vec3 gaze) {
        const Vec3 f = gaze, r = normalize(cross(f, Vec3{0.0f, 1.0f, 0.0f}));
        const Vec3 p{static_cast<float>(key[3] - key[2]) + push.x, static_cast<float>(key[4] - key[5]) + push.y, static_cast<float>(key[0] - key[1]) + push.z};
        Vec3 want = f * p.z + r * p.x + Vec3{0.0f, p.y, 0.0f};
        if (const float l = length(want); l > 1e-3f) want = want * (speed * times * (key[6] ? 5.0f : 1.0f) / std::max(l, 1.0f)), idle = 0.0f;
        else idle += dt;
        go = go + (want - go) * (1.0f - std::exp(-dt * 1.8f));
        eye = eye + go * dt;
        eye.y = std::max(eye.y, 18.0f);
        up = normalize(up + (Vec3{0.0f, 1.0f, 0.0f} - up) * (1.0f - std::exp(-dt * 1.5f)));   // (a shot may have had it on its side)
        fov += (60.0f - fov) * (1.0f - std::exp(-dt * 1.0f));
    }
    WormCamera camera() const { return {eye, eye + look() * 1000.0f, up, fov}; }
};

// What F1 shows.
const char* const kHelp =
    "# GIANT WORMS\n"
    "\n"
    "## CAMERAS\n"
    "1 - at the helm of the yacht\n"
    "2 - low on the water, where it comes up\n"
    "3 - at its foot, in the falling water\n"
    "4 - along its flank\n"
    "5 - the eye\n"
    "6 - in front of the jaws\n"
    "7 - behind the crown\n"
    "8 - where it dives\n"
    "9 - under the arch\n"
    "0 - dolly: one long ride along the worm\n"
    "Enter - back to the film\n"
    "|||\n"
    "# \xC2\xA0\n"
    "\n"
    "## AT THE HELM (1)\n"
    "W / S - more or less power\n"
    "A / D - steer\n"
    "Shift - jets\n"
    "Mouse - look round\n"
    "Untouched 30 s - she sails herself\n"
    "\n"
    "## FLYING\n"
    "W A S D - fly\n"
    "Space / Ctrl - up / down\n"
    "Mouse - look round\n"
    "Shift - five times faster\n"
    "Q / E - slower / faster\n"
    "\n"
    "## EVERYTHING\n"
    "Wheel - zoom\n"
    "J - ten times as fast, on and off\n"
    "V - headset on and off\n"
    "Print Screen - save the picture here, and copy it\n"
    "F1 - this page\n"
    "Esc - end\n"
    "|||\n"
    "# \xC2\xA0\n"
    "\n"
    "## IN THE HEADSET\n"
    "Left stick - fly where you look\n"
    "Right stick - turn, and up / down\n"
    "Grip - five times faster\n"
    "A / X - next / last camera\n"
    "B - back to the film\n"
    "Y - this page\n"
    "Left stick click - ten times as fast\n"
    "Right stick click - face the worm\n";
const char* const kNoHeadset =
    "# NO HEADSET\n"
    "\n"
    "Switch the headset on, connect it to this computer (Meta Quest Link, SteamVR) and press V again.\n";

GLuint makeProgram(const char* vert, const char* frag) {
    GLuint p = glCreateProgram();
    for (int k = 0; k < 2; ++k) {
        GLuint s = glCreateShader(k ? GL_FRAGMENT_SHADER : GL_VERTEX_SHADER);
        const char* src = k ? frag : vert;
        glShaderSource(s, 1, &src, nullptr);
        glCompileShader(s);
        GLint ok = 0;
        glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
        if (!ok) {
            char log[2048];
            glGetShaderInfoLog(s, sizeof log, nullptr, log);
            logMessage("worms: page: %s", log);
            return 0;
        }
        glAttachShader(p, s);
    }
    glLinkProgram(p);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    return ok ? p : 0;
}

// At the wheel: the head turns with the ship; left alone, it goes to the worms.
struct Captain {
    float yaw = 0.0f, pitch = 0.04f, idle = 0.0f;
    bool sailsHerself() const { return idle > 30.0f; }
    void turn(float dx, float dy) {
        yaw = std::remainder(yaw + dx * 0.0022f, kTau);
        pitch = std::clamp(pitch - dy * 0.0022f, -1.2f, 1.4f);
        idle = 0.0f;
    }
    void watch(float dt, const Yacht& y, WormScene& s) {
        idle += dt;
        if (!sailsHerself()) return;
        const WormActor& w = *s.worms.front();
        const Vec3 at = w.track->at(std::clamp(w.at(s.clock), s.leap.rise, s.leap.fall)), from = y.where() + y.out(y.helmEye());
        const Vec3 d{at.x - from.x, std::max(at.y, 300.0f) * 0.75f - from.y, at.z - from.z};
        const Basis& b = y.basis();
        const float x = dot(d, b.x), up = dot(d, b.y), z = dot(d, b.z), want = std::atan2(x, -z), high = std::clamp(std::atan2(up, std::hypot(x, z)), -0.1f, 0.62f);
        const float ease = 1.0f - std::exp(-dt * 0.9f);
        yaw = std::remainder(yaw + std::clamp(std::remainder(want - yaw, kTau) * ease, -0.7f * dt, 0.7f * dt), kTau);
        pitch += (high - pitch) * ease;
    }
    WormCamera camera(const Yacht& y) const {
        const Vec3 eye = y.where() + y.out(y.helmEye()), look = y.out({std::sin(yaw) * std::cos(pitch), std::sin(pitch), -std::cos(yaw) * std::cos(pitch)});
        return {eye, eye + look * 1000.0f, y.basis().y, 68.0f};
    }
};

#ifdef _WIN32
// The picture to the clipboard, as Print Screen should have it: Windows itself can get only black from a full screen of this kind.
bool clip(int w, int h, const char* toFile) {
    const std::size_t row = static_cast<std::size_t>(w) * 4u, bytes = row * static_cast<std::size_t>(h);
    BITMAPINFOHEADER head{};
    head.biSize = sizeof head;
    head.biWidth = w;
    head.biHeight = h;   // (from the bottom up, as GL reads)
    head.biPlanes = 1;
    head.biBitCount = 32;
    head.biSizeImage = static_cast<DWORD>(bytes);
    HGLOBAL block = GlobalAlloc(GMEM_MOVEABLE, sizeof head + bytes);
    if (!block) return false;
    auto* p = static_cast<unsigned char*>(GlobalLock(block));
    std::memcpy(p, &head, sizeof head);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    glReadPixels(0, 0, w, h, GL_BGRA, GL_UNSIGNED_BYTE, p + sizeof head);
    if (toFile) {   // (development: a .bmp instead, so that nobody's clipboard is touched)
        BITMAPFILEHEADER file{0x4D42, static_cast<DWORD>(sizeof file + sizeof head + bytes), 0, 0, static_cast<DWORD>(sizeof file + sizeof head)};
        if (std::FILE* f = std::fopen(toFile, "wb")) {
            std::fwrite(&file, sizeof file, 1, f);
            std::fwrite(p, 1, sizeof head + bytes, f);
            std::fclose(f);
        }
        GlobalUnlock(block);
        GlobalFree(block);
        return true;
    }
    GlobalUnlock(block);
    bool ok = false;
    if (OpenClipboard(nullptr)) {
        EmptyClipboard();
        ok = SetClipboardData(CF_DIB, block) != nullptr;
        CloseClipboard();
    }
    if (!ok) GlobalFree(block);
    return ok;
}
#endif

// The picture as a .png beside this program; where that folder takes no files (an installed screen saver's), in Pictures.
// (packed in its own thread: the picture goes on meanwhile)
std::thread savePicture(int w, int h) {
    std::vector<unsigned char> px(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 3);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, px.data());
    char when[64] = "";
    const std::time_t now = std::time(nullptr);
    std::strftime(when, sizeof when, "GiantWorms %Y-%m-%d %H-%M-%S", std::localtime(&now));
    return std::thread([w, h, px = std::move(px), name = std::string(when)] {
        for (const char* dir : {SDL_GetBasePath(), SDL_GetUserFolder(SDL_FOLDER_PICTURES)}) {
            if (!dir) continue;
            std::string path = std::string(dir) + name + ".png";
            for (int n = 2; SDL_GetPathInfo(path.c_str(), nullptr); ++n) path = std::string(dir) + name + " (" + std::to_string(n) + ").png";
            SDL_IOStream* f = SDL_IOFromFile(path.c_str(), "wb");
            if (!f) continue;
            // (GL's rows run from the bottom up: packed from the last one back)
            const int packed = stbi_write_png_to_func([](void* to, void* data, int size) { SDL_WriteIO(static_cast<SDL_IOStream*>(to), data, static_cast<std::size_t>(size)); },
                                                      f, w, h, 3, px.data() + static_cast<std::size_t>(h - 1) * static_cast<std::size_t>(w) * 3, -w * 3);
            const bool ok = SDL_CloseIO(f) && packed;
            if (ok) {
                logMessage("worms: picture saved as %s", path.c_str());
                return;
            }
            SDL_RemovePath(path.c_str());
        }
        logMessage("worms: the picture could not be saved");
    });
}

// A page of text over the picture, and the headset's picture in the window.
class Pages {
public:
    bool start() {
        program_ = makeProgram(
            "#version 330 core\nuniform mat4 uAt;\nuniform vec4 uPart;\nout vec2 vUV;\n"
            "void main() { vec2 q = vec2(gl_VertexID & 1, gl_VertexID >> 1); vUV = uPart.xy + q * uPart.zw; gl_Position = uAt * vec4(q * 2.0 - 1.0, 0.0, 1.0); }\n",
            "#version 330 core\nuniform sampler2D uPage;\nuniform int uKind;\nuniform float uShow;\nin vec2 vUV;\nout vec4 oColour;\n"
            "void main() {\n"
            "    vec4 t = texture(uPage, vUV);\n"
            "    if (uKind == 1) { oColour = vec4(t.rgb, 1.0); return; }\n"
            "    if (uKind == 2) { oColour = vec4(mix(t.rgb * 12.92, 1.055 * pow(max(t.rgb, vec3(1e-5)), vec3(1.0 / 2.4)) - 0.055, step(0.0031308, t.rgb)), 1.0); return; }\n"
            "    vec3 ink = vec3(0.86, 0.92, 0.98) * t.r + vec3(0.25, 0.92, 0.95) * t.g;\n"
            "    float a = max(t.r, t.g);\n"
            "    oColour = vec4(mix(vec3(0.008, 0.016, 0.030), ink / max(a, 0.01), a), mix(0.80, 1.0, a) * uShow);\n"
            "}\n");
        glGenVertexArrays(1, &none_);
        return program_ != 0;
    }
    // Text as a texture, its body `px` pixels high.
    void set(const char* text, int width, int px) {
        if (text == text_ && width == width_) return;
        text_ = text;
        width_ = width;
        render::TextPage page;
        if (!render::layoutPage(text, width, px, page)) {   // (no system fonts to set it in: to the console)
            for (const std::string& l : render::plainLines(text)) std::fprintf(stderr, "%s\n", l.c_str());
            w_ = h_ = 0;
            return;
        }
        // With a margin all round.
        const int m = px * 2;
        w_ = page.width + 2 * m;
        h_ = page.height + 2 * m;
        std::vector<unsigned char> all(static_cast<std::size_t>(w_) * static_cast<std::size_t>(h_) * 2u, 0);
        for (int y = 0; y < page.height; ++y)
            std::memcpy(&all[(static_cast<std::size_t>(h_ - 1 - m - y) * static_cast<std::size_t>(w_) + static_cast<std::size_t>(m)) * 2u],
                        &page.pixels[static_cast<std::size_t>(y) * static_cast<std::size_t>(page.width) * 2u], static_cast<std::size_t>(page.width) * 2u);
        if (!texture_) glGenTextures(1, &texture_);
        glBindTexture(GL_TEXTURE_2D, texture_);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RG8, w_, h_, 0, GL_RG, GL_UNSIGNED_BYTE, all.data());
        glGenerateMipmap(GL_TEXTURE_2D);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    // In the middle of the window, a pixel of it on a pixel.
    void flat(int w, int h, float show) {
        Mat4 m;
        m.m[0] = static_cast<float>(w_) / static_cast<float>(w);
        m.m[5] = static_cast<float>(h_) / static_cast<float>(h);
        m.m[12] = (w - w_) % 2 ? 1.0f / static_cast<float>(w) : 0.0f;   // (on whole pixels)
        m.m[13] = (h - h_) % 2 ? 1.0f / static_cast<float>(h) : 0.0f;
        quad(texture_, m, {0.0f, 0.0f, 1.0f, 1.0f}, 0, show);
    }
    // Standing in a room, `wide` metres across.
    void standing(const Mat4& view, Vec3 at, Vec3 right, float wide, float show) {
        const float x = 0.5f * wide, y = x * static_cast<float>(h_) / static_cast<float>(std::max(w_, 1));
        const Vec3 n = cross(right, Vec3{0.0f, 1.0f, 0.0f});
        Mat4 m;
        m.m[0] = right.x * x; m.m[1] = 0.0f; m.m[2] = right.z * x;
        m.m[5] = y;
        m.m[8] = n.x; m.m[9] = n.y; m.m[10] = n.z;
        m.m[12] = at.x; m.m[13] = at.y; m.m[14] = at.z;
        quad(texture_, view * m, {0.0f, 0.0f, 1.0f, 1.0f}, 0, show);
    }
    // An eye's picture filling the window, what does not fit of it left out.
    void mirror(GLuint texture, int tw, int th, int w, int h, bool linear) {
        const float a = static_cast<float>(w) * static_cast<float>(th) / (static_cast<float>(h) * static_cast<float>(tw));   // the window's shape in the picture's
        const float x = a < 1.0f ? a : 1.0f, y = a < 1.0f ? 1.0f : 1.0f / a;
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        quad(texture, Mat4{}, {0.5f - 0.5f * x, 0.5f - 0.5f * y, x, y}, linear ? 2 : 1, 1.0f);
    }

private:
    void quad(GLuint texture, const Mat4& at, Vec4 part, int kind, float show) {
        if (!texture) return;
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_CULL_FACE);
        if (kind == 0) {
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        }
        glUseProgram(program_);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, texture);
        glUniform1i(glGetUniformLocation(program_, "uPage"), 0);
        glUniform1i(glGetUniformLocation(program_, "uKind"), kind);
        glUniform1f(glGetUniformLocation(program_, "uShow"), show);
        glUniform4f(glGetUniformLocation(program_, "uPart"), part.x, part.y, part.z, part.w);
        glUniformMatrix4fv(glGetUniformLocation(program_, "uAt"), 1, GL_FALSE, at.m);
        glBindVertexArray(none_);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        glBindVertexArray(0);
        glDisable(GL_BLEND);
        glEnable(GL_DEPTH_TEST);
    }
    GLuint program_ = 0, none_ = 0, texture_ = 0;
    const char* text_ = nullptr;
    int width_ = 0, w_ = 0, h_ = 0;
};

// The runtime's images have one sample a pixel: each eye is drawn with four and brought down into its image.
class Smooth {
public:
    bool bind(GLuint image, int w, int h) {
        GLint format = GL_RGBA8;
        glBindTexture(GL_TEXTURE_2D, image);
        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_INTERNAL_FORMAT, &format);
        linear = format == GL_SRGB8_ALPHA8 || format == GL_SRGB8;
        if (w != w_ || h != h_ || format != format_) {
            static const auto store = reinterpret_cast<PFNGLRENDERBUFFERSTORAGEMULTISAMPLEPROC>(SDL_GL_GetProcAddress("glRenderbufferStorageMultisample"));
            w_ = w;
            h_ = h;
            format_ = format;
            if (!frame_) {
                glGenFramebuffers(1, &frame_);
                glGenRenderbuffers(2, part_);
            }
            glBindFramebuffer(GL_FRAMEBUFFER, frame_);
            whole_ = store != nullptr;
            for (int k = 0; k < 2 && whole_; ++k) {
                glBindRenderbuffer(GL_RENDERBUFFER, part_[k]);
                store(GL_RENDERBUFFER, 4, k ? GL_DEPTH_COMPONENT24 : static_cast<GLenum>(format), w, h);
                glFramebufferRenderbuffer(GL_FRAMEBUFFER, k ? GL_DEPTH_ATTACHMENT : GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, part_[k]);
            }
            whole_ = whole_ && glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
            logMessage("worms: eyes %dx%d, format %x, %s", w, h, static_cast<unsigned>(format), whole_ ? "four samples" : "one sample");
        }
        if (whole_) glBindFramebuffer(GL_FRAMEBUFFER, frame_);
        return whole_;
    }
    void into(GLuint framebuffer) {
        glBindFramebuffer(GL_READ_FRAMEBUFFER, frame_);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, framebuffer);
        glBlitFramebuffer(0, 0, w_, h_, 0, 0, w_, h_, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    }
    bool linear = false;   // what is read from it has to be made sRGB again

private:
    GLuint frame_ = 0, part_[2] = {0, 0};
    int w_ = 0, h_ = 0;
    GLint format_ = 0;
    bool whole_ = false;
};

// The room the headset's wearer is in: it goes where the camera goes, but it is never tilted, and it turns only at a cut or by the stick.
struct Room {
    float yaw = 0.0f;
    Vec3 front() const { return {std::sin(yaw), 0.0f, std::cos(yaw)}; }
    Vec3 out(Vec3 v) const {   // a direction of the room's in the world
        const Vec3 f = front();
        return cross(f, Vec3{0.0f, 1.0f, 0.0f}) * v.x + Vec3{0.0f, v.y, 0.0f} - f * v.z;
    }
    void face(const WormCamera& c) { yaw = std::atan2(c.at.x - c.eye.x, c.at.z - c.eye.z); }
};

}  // namespace

#ifdef _WIN32
// On a laptop with two graphics cards: the fast one.
extern "C" {
__declspec(dllexport) unsigned long NvOptimusEnablement = 1;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}
#endif

int main(int argc, char** argv) {
    int width = 0, height = 0, frames = 0, only = -1, others = 2, held = -1;
    long long seed = -1;
    double into = 0.0;
    bool hidden = false, headset = false, noHeadset = false, asSaver = false, help = false;
    const char* dump = nullptr;
    const char* grab = nullptr;   // (development: where Print Screen writes instead of the clipboard)
    bool wanted_picture = false;
    int stirred = 0;   // (development: pixels the mouse is made to move in each of the first 30 frames)
    const char* log = nullptr;
    float rate = 1.0f;
    for (int i = 1; i < argc; ++i) {
        const char* a = argv[i];
        auto next = [&]() { return i + 1 < argc ? argv[++i] : ""; };
        if ((a[0] == '/' || a[0] == '-') && (a[1] == 'c' || a[1] == 'C' || a[1] == 'p' || a[1] == 'P') && (a[2] == 0 || a[2] == ':')) return 0;
        if ((a[0] == '/' || a[0] == '-') && (a[1] == 's' || a[1] == 'S') && a[2] == 0) asSaver = true;   // (Windows starts the screen saver)
        if (!std::strcmp(a, "--window")) std::sscanf(next(), "%dx%d", &width, &height);
        else if (!std::strcmp(a, "--seed")) seed = std::atoll(next());
        else if (!std::strcmp(a, "--others")) others = std::atoi(next());
        else if (!std::strcmp(a, "--shot")) only = std::clamp(std::atoi(next()), 0, kShots - 1);
        else if (!std::strcmp(a, "--camera")) held = std::clamp(std::atoi(next()), 0, 9);
        else if (!std::strcmp(a, "--into")) into = std::atof(next());
        else if (!std::strcmp(a, "--frames")) frames = std::atoi(next());
        else if (!std::strcmp(a, "--dump")) dump = next();
        else if (!std::strcmp(a, "--log")) log = next();
        else if (!std::strcmp(a, "--grab")) grab = next();
        else if (!std::strcmp(a, "--stir")) stirred = std::atoi(next());
        else if (!std::strcmp(a, "--hidden")) hidden = true;
        else if (!std::strcmp(a, "--vr")) headset = true;
        else if (!std::strcmp(a, "--novr")) noHeadset = true;   // (no looking for a headset)
        else if (!std::strcmp(a, "--help-page")) help = true;
        else if (!std::strcmp(a, "--fast")) rate = kFast;
    }
    // One file, and it leaves none behind: no log unless one is asked for.
#ifdef _WIN32
    logSetFile(log ? log : "NUL");
#else
    logSetFile(log ? log : "/dev/null");
#endif
    if (!SDL_Init(SDL_INIT_VIDEO)) return 1;
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, 1);
    SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, 4);
    const bool full = width <= 0;
    SDL_Window* win = SDL_CreateWindow("Giant Worms", full ? 1920 : width, full ? 1080 : height,
                                       SDL_WINDOW_OPENGL | SDL_WINDOW_HIGH_PIXEL_DENSITY | (full ? SDL_WINDOW_FULLSCREEN : 0) | (hidden ? SDL_WINDOW_HIDDEN : 0));
    SDL_GLContext ctx = win ? SDL_GL_CreateContext(win) : nullptr;
    if (!ctx || gl::loadFunctions()) {
        if (!hidden) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Giant Worms", "This computer's graphics driver has no OpenGL 3.3. A newer driver may have it.", win);
        return 1;
    }
    SDL_GL_SetSwapInterval(1);
    if (full) SDL_HideCursor();
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    SDL_GL_SwapWindow(win);

    WormScene scene;
    Pages pages;
    if (!scene.start() || !pages.start()) {
        if (!hidden) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Giant Worms", "This computer's graphics driver refused to draw the worms. A newer driver may do it.", win);
        return 1;
    }
    if (seed < 0) seed = static_cast<long long>(std::time(nullptr) % 100000);
    Film film(scene);
    Yacht yacht;
    Captain captain;
    if (!yacht.start()) {
        if (!hidden) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Giant Worms", "This computer's graphics driver refused to draw the yacht. A newer driver may do it.", win);
        return 1;
    }
    int shot = only >= 0 ? only : 0;
    auto view = [&](double clock) { return held == 1 ? captain.camera(yacht) : held >= 0 ? film.place(held, clock) : film.camera(shot, clock); };
    auto moor = [&] {   // out where she sails: well off where the first worm comes up, going round it
        const float a = 2.1f + 6.0f * hashUnit(hashCombine(static_cast<std::uint32_t>(seed), 11u));
        yacht.put({3100.0f * std::sin(a), 0.0f, 3100.0f * std::cos(a)}, a + 0.5f * kPi, 4.0f);
    };
    auto load = [&] {
        scene.load(static_cast<std::uint32_t>(seed), others);
        film.begin();
    };
    Hand hand;
    Room room;
    auto open = [&](double from) {   // the first picture after a jump of the clock
        scene.clock = from;
        const Vec3 eye = hand.on ? hand.eye : view(from).eye;
        scene.jump(from, eye);
        yacht.step(0.05f, scene, {}, true);
    };
    load();
    moor();   // (once: from here on she is simply somewhere on that sea, sailing)
    open((held >= 0 ? film.opens(held) : film.cut(shot).from) + into);

    // leaving: it gets dark; home: and then the film goes on
    bool running = true, leaving = false, home = false;
    int frame = 0, slow = 0, eyes = 0, pace = -1;
    WormCamera shown = view(scene.clock);
    room.face(shown);
    float lit = 0.0f, page = 0.0f, note = 0.0f;
    Vec3 boardAt{0.0f, 0.0f, 0.0f}, boardRight{1.0f, 0.0f, 0.0f};   // the page in the headset's room
    bool board = false;
    int tall = 1080;
    scene.extra = [&](const WormEye& e, const std::function<void(unsigned, const Mat4&)>& use) { yacht.draw(e, scene, use, tall); };
    const char* words = kHelp;
    Smooth smooth;
    auto setPace = [&](int interval) {
        if (pace != interval) SDL_GL_SetSwapInterval(interval), pace = interval;
    };
    float stir = 0.0f;   // how much the mouse has moved of late
    auto letGo = [&] {
        hand.on = false;
        SDL_SetWindowRelativeMouseMode(win, false);
    };
    float zoom = 1.0f;   // by the mouse wheel; a new camera starts without it
    auto choose = [&](int k) {   // a camera
        held = k;
        zoom = 1.0f;
        leaving = home = false;
        letGo();
        if (k == 1) captain = {};
        stir = 0.0f;
        SDL_SetWindowRelativeMouseMode(win, true);   // the mouse looks round at once
        room.face(view(scene.clock));
    };
    auto toFilm = [&] {
        if (held >= 0 || hand.on) home = leaving = true;
        zoom = 1.0f;
        SDL_SetWindowRelativeMouseMode(win, false);
    };
    auto seize = [&] {   // the camera by hand
        leaving = home = false;
        if (hand.on) return;
        hand.take(shown);
        SDL_SetWindowRelativeMouseMode(win, true);
    };
    auto toHeadset = [&](bool on) {
        if (on && !vr::running()) {
            if (vr::init("Giant Worms")) room.face(shown), board = false;
            else note = 7.0f;
        } else if (!on && vr::running()) vr::shutdown();
    };
    if (headset) toHeadset(true);
    // A headset is looked for by itself: at the start, and again every little while until one is there (V puts it away, and then it is not looked for).
    // Not as the screen saver: asking some runtimes for a headset starts them, with nobody there. V still calls it.
    const bool lookFor = !headset && !noHeadset && !asSaver && !hidden && !dump && frames <= 0 && !grab;
    bool putAway = false;
    Uint64 lastLook = SDL_GetTicksNS();
    auto look = [&] {
        lastLook = SDL_GetTicksNS();
        if (vr::init("Giant Worms")) room.face(shown), board = false;
    };
    if (lookFor) look();
    SDL_RaiseWindow(win);   // (the keys and the mouse are its own from the start)
    SDL_SetWindowRelativeMouseMode(win, true);
    std::thread saving;
    Uint64 was = SDL_GetTicksNS();
    bool blanked = false;   // the window has been made black, once, for as long as the headset is worn
    auto blank = [&] {
        if (blanked) return;
        blanked = true;
        int bw = width, bh = height;
        SDL_GetWindowSizeInPixels(win, &bw, &bh);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, bw, bh);
        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        SDL_GL_SwapWindow(win);
    };
    long long lastShown = 0;   // the display time of the headset's last frame
    const Uint64 began = was;
    while (running) {
        // The headset's frame comes first: it waits for the headset, and says where the head will be.
        if (vr::running() && vr::ended()) vr::shutdown(), lastLook = SDL_GetTicksNS();
        if (lookFor && !putAway && !vr::running() && SDL_GetTicksNS() - lastLook > 15000000000ull) look();
        const bool worn = vr::running() && vr::beginFrame(), stereo = worn && vr::shouldRender();
        SDL_Event e;
        stir *= 0.9f;
        if (stirred && frame >= 40 && frame < 70) {
            SDL_Event m{};
            m.type = SDL_EVENT_MOUSE_MOTION;
            m.motion.xrel = static_cast<float>(stirred);
            SDL_PushEvent(&m);
        }
        while (SDL_PollEvent(&e)) {
            switch (e.type) {
                case SDL_EVENT_QUIT: running = false; break;
                case SDL_EVENT_WINDOW_FOCUS_LOST: std::fill(std::begin(hand.key), std::end(hand.key), false); break;
                case SDL_EVENT_MOUSE_MOTION:
                    if (stereo) break;
                    if (hand.on) hand.turn(e.motion.xrel / zoom, e.motion.yrel / zoom);
                    else if (frame > 20) {   // from a chosen camera, or the film: a real movement, not a table's trembling
                        stir += std::abs(e.motion.xrel) + std::abs(e.motion.yrel);
                        if (stir < (held >= 0 ? 8.0f : 24.0f) && !(held == 1 && captain.idle < 3.0f)) break;   // (once looking, any movement)
                        if (held == 1) captain.turn(e.motion.xrel / zoom, e.motion.yrel / zoom);
                        else seize(), hand.turn(e.motion.xrel / zoom, e.motion.yrel / zoom);
                    }
                    break;
                case SDL_EVENT_MOUSE_WHEEL:
                    zoom = std::clamp(zoom * std::exp(0.18f * e.wheel.y), 0.7f, 12.0f);
                    hand.idle = 0.0f;
                    break;
                case SDL_EVENT_KEY_UP:
                    if (e.key.scancode == SDL_SCANCODE_PRINTSCREEN) wanted_picture = true;   // (on release: after Windows has put its own there)
                    if (const int k = Hand::which(e.key.scancode); k >= 0) hand.key[k] = false;
                    break;
                case SDL_EVENT_KEY_DOWN: {
                    if (e.key.repeat) break;
                    const SDL_Scancode c = e.key.scancode;
                    const int key = static_cast<int>(c);
                    if (c == SDL_SCANCODE_ESCAPE) {
                        if (help) help = false;   // (first the help page, then the message about the headset, then the program)
                        else if (note > 0.0f) note = 0.0f;
                        else running = false;
                    }
                    else if (c == SDL_SCANCODE_F1) help = !help, note = 0.0f;
                    else if (c == SDL_SCANCODE_Q || c == SDL_SCANCODE_E) hand.speed = std::clamp(hand.speed * (c == SDL_SCANCODE_E ? 1.5f : 1.0f / 1.5f), 25.0f, 2500.0f), hand.idle = 0.0f;
                    else if (c == SDL_SCANCODE_J) rate = rate > 1.0f ? 1.0f : kFast;
                    else if (c == SDL_SCANCODE_V) {
                        if (note > 0.0f) note = 0.0f;
                        else putAway = vr::running(), toHeadset(!vr::running());
                    }
                    else if (c >= SDL_SCANCODE_1 && c <= SDL_SCANCODE_0) choose((key - static_cast<int>(SDL_SCANCODE_1) + 1) % 10);
                    else if (c >= SDL_SCANCODE_KP_1 && c <= SDL_SCANCODE_KP_0) choose((key - static_cast<int>(SDL_SCANCODE_KP_1) + 1) % 10);
                    else if (c == SDL_SCANCODE_RETURN || c == SDL_SCANCODE_KP_ENTER) toFilm();
                    else if (const int k = Hand::which(c); k >= 0) {
                        hand.key[k] = true;
                        if (held == 1) captain.idle = 0.0f;   // the keys are the ship's
                        else if (k != 6) seize();
                    }
                    break;
                }
                default: break;
            }
        }
        const Uint64 now = SDL_GetTicksNS();
        const float real = static_cast<float>(static_cast<double>(now - was) * 1e-9);
        float dt = dump ? 1.0f / 60.0f : std::min(real, 0.1f);
        was = now;
        if (worn && !dump) {   // in the headset the step is the time between the frames' display times: steady, as the headset shows them
            const long long shownAt = vr::displayTime();
            if (shownAt > lastShown && lastShown > 0) dt = std::clamp(static_cast<float>(static_cast<double>(shownAt - lastShown) * 1e-9), 0.0f, 0.1f);
            else if (lastShown > 0) dt = 1.0f / vr::displayRate();   // (the same frame twice)
            lastShown = shownAt;
        } else lastShown = 0;
        if (frame > 2 && real > (stereo ? 1.5f / vr::displayRate() : 0.0185f)) ++slow;

        // The headset's controllers.
        Vec3 push{0.0f, 0.0f, 0.0f}, gaze = hand.look();
        float quick = 1.0f;
        if (stereo) {
            const vr::Input& in = vr::input();
            gaze = room.out(vr::view(0)->basis.z * -1.0f);
            auto dead = [](float v) { return std::abs(v) < 0.18f ? 0.0f : v; };
            const bool upDown = std::abs(in.stickY[1]) > std::abs(in.stickX[1]);   // the right stick does one thing at a time: up and down, or turning
            push = {dead(in.stickX[0]), upDown ? dead(in.stickY[1]) : 0.0f, dead(in.stickY[0])};
            if (std::max(in.squeeze[0], in.squeeze[1]) > 0.5f) quick = 5.0f;
            if (length(push) > 0.0f) {
                if (held == 1) captain.idle = 0.0f;
                else seize();
            }
            if (const float turn = upDown ? 0.0f : dead(in.stickX[1]); turn != 0.0f) {   // smooth turning: up to 100 degrees a second
                room.yaw -= turn * kPi * (100.0f / 180.0f) * dt;
                hand.idle = 0.0f;
            }
            if (in.lowerEdge[1]) choose(held < 0 ? 1 : (held + 1) % 10);
            if (in.lowerEdge[0]) choose(held < 0 ? 0 : (held + 9) % 10);
            if (in.upperEdge[1]) toFilm();
            if (in.upperEdge[0]) help = !help, note = 0.0f;
            if (in.stickClickEdge[0]) rate = rate > 1.0f ? 1.0f : kFast;
            if (in.stickClickEdge[1]) {
                WormCamera c = shown;
                const WormActor& first = *scene.worms.front();
                c.at = first.track->at(std::clamp(first.at(scene.clock), scene.leap.rise, scene.leap.fall));
                room.face(c);
            }
        }

        // By hand, from a camera that was chosen, or the film. Whatever has come to its end gets dark first.
        const Cut& cut = film.cut(shot);
        const double end = hand.on ? kLast : held >= 0 ? film.ends(held) : cut.from + static_cast<double>(cut.lasts);
        if (hand.on) {
            // (the farther from them, the faster: their size would otherwise make it feel like standing)
            float near_ = 1e9f;
            for (const auto& w : scene.worms)
                for (int k = 0; k < 24; ++k) near_ = std::min(near_, length(w->track->at(w->at(scene.clock) - static_cast<double>(w->build.length) * k / 23.0) - hand.eye));
            hand.fly(dt, rate * quick * std::clamp(near_ / 900.0f, 1.0f, 6.0f), push, gaze);
            hand.eye = film.clear(hand.eye, scene.clock, false);
            if (hand.idle > 30.0f) leaving = true;
        }
        bool jumped = false;
        auto another = [&] {   // another worm, and others with it
            seed += 1 + 3 * (others + 1);
            load();
        };
        if (held < 0 && !hand.on && !leaving) {
            if (scene.clock >= end) {
                if (only < 0 && ++shot >= kShots) shot = 0, another();
                open(film.cut(shot).from);
                jumped = true;
            }
        } else {
            if (scene.clock >= end) leaving = true;
            if (leaving && lit <= 0.0f) {
                const bool back = home || hand.idle > 30.0f;
                if (hand.on && back) letGo();
                if (home) held = -1;
                leaving = home = false;
                if (held < 0 && !hand.on) {   // the film goes on with the next shot that is still to come, or with other worms
                    while (only < 0 && shot < kShots && film.cut(shot).from < scene.clock) ++shot;
                    if (shot >= kShots) shot = 0;
                    if (film.cut(shot).from < scene.clock) another();
                    open(film.cut(shot).from);
                } else if (scene.clock >= (hand.on ? kLast : film.ends(held))) {
                    another();
                    open(film.opens(hand.on ? 2 : held));
                }
                jumped = true;
            }
        }
        if (jumped) {
            lit = 0.0f;
            if (!hand.on) room.face(view(scene.clock));
            was = SDL_GetTicksNS();
        } else scene.advance(frame > 0 ? dt : 0.0f, shown.eye, rate);
        {   // the yacht: by the hand on her wheel, or by herself
            const bool mine = held == 1 && !captain.sailsHerself();
            Yacht::Helm helm;
            if (mine) {
                helm.power = std::clamp(static_cast<float>(hand.key[0] - hand.key[1]) + push.z, -1.0f, 1.0f);
                helm.rudder = std::clamp(static_cast<float>(hand.key[3] - hand.key[2]) + push.x, -1.0f, 1.0f);
                helm.boost = hand.key[6] || quick > 1.0f;
                if (helm.power != 0.0f || helm.rudder != 0.0f) captain.idle = 0.0f;
            }
            if (frame > 0 && !jumped) yacht.step(dt * rate, scene, helm, !mine);
            if (held == 1) captain.watch(dt, yacht, scene);
            yacht.captain = held != 1;
        }
        float wanted = leaving ? 0.0f : 1.0f;
        if (held < 0 && !hand.on && !leaving) {   // (a shot gets dark in as many seconds however fast the clock runs)
            const Cut& c = film.cut(shot);
            const double in = scene.clock - c.from, left = static_cast<double>(c.lasts) - in;
            wanted = std::clamp(static_cast<float>(std::min(in, left)) / (kFade * rate), 0.0f, 1.0f);
        }
        lit += std::clamp(wanted - lit, -dt / kFade, dt / kFade);
        if (dump && into > 0.0 && frame == 0) lit = wanted;
        const float fade = smoothstep(0.0f, 1.0f, lit);
        shown = hand.on ? hand.camera() : view(scene.clock);
        const bool aboard = held == 1 && !hand.on;
        if (aboard && stereo) room.yaw = yacht.yaw();

        note = std::max(note - dt, 0.0f);
        page += std::clamp((help || note > 0.0f ? 1.0f : 0.0f) - page, -dt * 4.0f, dt * 4.0f);
        if (help || note > 0.0f) words = help ? kHelp : kNoHeadset;
        int w = width, h = height;
        SDL_GetWindowSizeInPixels(win, &w, &h);
        scene.prepare(-1.0f);
        if (stereo) {
            setPace(0);
            ++eyes;
            if (page <= 0.0f) board = false;
            else {
                if (!board) {   // it hangs where the wearer looked when it was called
                    const vr::View& v = *vr::view(0);
                    Vec3 f{-v.basis.z.x, 0.0f, -v.basis.z.z};
                    f = length(f) > 0.05f ? normalize(f) : Vec3{0.0f, 0.0f, -1.0f};
                    boardAt = v.position + f * 1.7f;
                    boardRight = cross(f, Vec3{0.0f, 1.0f, 0.0f});
                    board = true;
                }
                pages.set(words, words == kHelp ? 1500 : 900, 26);
            }
            for (int i = 0; i < vr::viewCount(); ++i) {
                const vr::View& v = *vr::view(i);
                WormEye eye;
                eye.basis.x = room.out(v.basis.x);
                eye.basis.y = room.out(v.basis.y);
                eye.basis.z = room.out(v.basis.z);
                eye.anchor = shown.eye;
                eye.head = room.out(v.position);
                eye.at = eye.anchor + eye.head;
                eye.aboard = aboard;
                eye.offset = yacht.out(yacht.helmEye()) + eye.head;
                eye.left = v.tanLeft;
                eye.right = v.tanRight;
                eye.down = v.tanDown;
                eye.up = v.tanUp;
                const bool four = smooth.bind(v.texture, v.width, v.height);
                tall = v.height;
                if (!four) glBindFramebuffer(GL_FRAMEBUFFER, v.framebuffer);
                scene.drawEye(eye, v.width, v.height, fade);
                if (page > 0.0f) {   // in the room itself: the world's numbers are too big for something so near
                    const Mat4 look = mat4Frustum(v.tanLeft, v.tanRight, v.tanDown, v.tanUp, 0.05f, 50.0f) * mat4View(v.basis, v.position);
                    pages.standing(look, boardAt, boardRight, words == kHelp ? 1.9f : 1.1f, smoothstep(0.0f, 1.0f, page));
                }
                if (four) smooth.into(v.framebuffer);
            }
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            blank();   // (no mirror of the headset on the screen: it only costs the headset time)
        } else if (worn) {
            setPace(0);   // (the headset wants no picture this frame: the window is left alone, not drawn with the desktop view)
            blank();
        } else {
            setPace(1);
            blanked = false;
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            WormCamera lens = shown;
            lens.fov = std::atan(std::tan(shown.fov * kPi / 360.0f) / zoom) * 360.0f / kPi;
            WormEye eye = eyeOf(lens, static_cast<float>(w) / static_cast<float>(std::max(h, 1)));
            eye.aboard = aboard;
            eye.offset = yacht.out(yacht.helmEye());
            tall = h;
            scene.drawEye(eye, w, h, fade);
            if (page > 0.0f) {
                const int px = std::max(std::min(h / 45, w / 80), 11);
                pages.set(words, words == kHelp ? px * 66 : px * 36, px);
                pages.flat(w, h, smoothstep(0.0f, 1.0f, page));
            }
        }
        ++frame;
        const bool last = frames > 0 && frame >= frames;
        if (last && dump) {
            std::vector<unsigned char> px(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 3);
            glPixelStorei(GL_PACK_ALIGNMENT, 1);
            glReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, px.data());
            stbi_flip_vertically_on_write(1);
            stbi_write_png(dump, w, h, 3, px.data(), w * 3);
        }
#ifdef _WIN32
        if (wanted_picture || (grab && last)) {
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            if (!clip(w, h, grab)) logMessage("worms: the clipboard would not take the picture");
        }
#endif
        if (wanted_picture) {
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            if (saving.joinable()) saving.join();
            saving = savePicture(w, h);
            wanted_picture = false;
        }
        if (worn) vr::endFrame();
        if (!worn) SDL_GL_SwapWindow(win);
        if (last) running = false;
    }
    if (frames > 0)
        logMessage("worms: %s, clock %.0f, %d frames, %.1f a second, %d late", kNames[shot], scene.clock, frame, static_cast<double>(frame) * 1e9 / static_cast<double>(std::max<Uint64>(SDL_GetTicksNS() - began, 1)), slow);
    if (frames > 0 || hidden)
        logMessage("worms: ended after %d frames, by hand %d, camera %d, rate %.0f, clock %.0f, page %d, in the headset %d, turned %.0f, eye %.0f %.0f %.0f, yacht %.1f m/s heading %.0f, looking %.0f (helm %.0f)", frame, hand.on ? 1 : 0, held, static_cast<double>(rate), scene.clock, help ? 1 : 0, eyes,
                   static_cast<double>(room.yaw * 180.0f / kPi), static_cast<double>(shown.eye.x), static_cast<double>(shown.eye.y), static_cast<double>(shown.eye.z),
                   static_cast<double>(yacht.speed()), static_cast<double>(yacht.yaw() * 180.0f / kPi), static_cast<double>(hand.yaw * 180.0f / kPi), static_cast<double>(captain.yaw * 180.0f / kPi));
    if (saving.joinable()) saving.join();
    if (vr::running()) vr::shutdown();
    yacht.stop();
    scene.stop();
    SDL_GL_DestroyContext(ctx);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}
