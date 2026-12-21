// The sea with worms in it: the worms over a stand-in sea and sky.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

#include "core/mathx.hpp"
#include "gfx/mesh.hpp"
#include "world/worm.hpp"

struct WormActor {
    mc::world::worm::Build build;
    std::unique_ptr<mc::world::worm::Track> track;
    double start = 0.0;          // where its head's base is when the clock is at 0
    mc::gfx::Mesh mesh;
    unsigned dripVao = 0, dripVbo = 0;
    double at(double clock) const { return start + static_cast<double>(mc::world::worm::kSpeed) * clock; }
};

struct WormCamera {
    mc::Vec3 eye{0.0f, 100.0f, 0.0f}, at{0.0f, 0.0f, 0.0f}, up{0.0f, 1.0f, 0.0f};
    float fov = 50.0f;
};

// One eye: where, which way (z behind it), and the tangents of the four edges of what it sees - a headset's are not even.
struct WormEye {
    mc::Basis basis;
    mc::Vec3 at;
    mc::Vec3 anchor, head;    // `at` again, as two that are never added for drawing: the camera, and from it the wearer's eye
    float left = -1.0f, right = 1.0f, down = -1.0f, up = 1.0f;
    bool aboard = false;      // on the yacht
    mc::Vec3 offset;          // and then: from where she is
};
float nearOf(const WormEye& eye);
WormEye eyeOf(const WormCamera& camera, float aspect);
mc::Mat4 viewOf(const WormEye& eye);   // with its projection
// A program of the scene's: the worm's skin and the sea's common part go in front of both.
unsigned wormProgram(const char* vert, const char* frag, const char* name);

class WormScene {
public:
    bool start();   // with a GL context
    void stop();
    // `seed`'s worm comes up through the surface at clock 0 for one of its great rises; `others` more are put round it, clear of it and of each other.
    void load(std::uint32_t seed, int others);
    // The clock jumps: the spray is made again as it would be by then.
    void jump(double clock, mc::Vec3 eye);
    // `rate` times as fast. Ripples, bubbles and the pulse of the lamps keep their own pace, or they would flash.
    void advance(float dt, mc::Vec3 eye, float rate = 1.0f);
    // `jaw` below 0: each as it does by itself. `fade` 0 black, 1 as it is.
    void draw(const WormCamera& camera, int width, int height, float jaw, float fade);
    // The same in two steps, for two eyes: what both see, then each, into the framebuffer that is bound.
    void prepare(float jaw);
    void drawEye(const WormEye& eye, int width, int height, float fade);

    // What goes through the surface now, how high the sea is at a place, and the drops' program.
    const std::vector<mc::world::worm::Contact>& contacts() const { return hits_; }
    float seaAt(mc::Vec2 at) const;
    unsigned sprayProgram() const { return spray_; }
    std::vector<mc::Vec4> wake;   // the yacht's: x, z, its age, how strong; the newest first
    // Drawn last, each eye: `use` binds a program with what all share and the matrix given.
    std::function<void(const WormEye&, const std::function<void(unsigned, const mc::Mat4&)>&)> extra;

    double clock = 0.0;
    std::vector<std::unique_ptr<WormActor>> worms;
    mc::world::worm::Leap leap;   // the first worm's great rise

private:
    struct Joints { mc::Mat4 m[mc::world::worm::kJoints]; };
    std::vector<mc::world::worm::Pose> poses_;
    std::vector<Joints> joints_;
    std::vector<float> jaws_;
    double calm_ = 0.0;
    void touch(mc::Vec3 eye);
    unsigned skin_ = 0, drip_ = 0, spray_ = 0, sea_ = 0, sky_ = 0, none_ = 0, sprayVao_ = 0, sprayVbo_ = 0;
    mc::gfx::Mesh water_;
    mc::world::worm::Spray drops_{24000};
    std::vector<mc::world::worm::Contact> hits_;
};
