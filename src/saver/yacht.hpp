// The yacht of the worm screen saver: a varnished mahogany sloop of the old school on carbon foils, with neon along her sheer. She is what the worms are
// measured by. Thirty metres long; sailed by hand from the wheel (camera 1), by herself otherwise.
//
// Her own axes: x to starboard, y up from the line she floats at, z aft; metres.
#pragma once

#include <functional>
#include <vector>

#include "core/mathx.hpp"
#include "gfx/mesh.hpp"
#include "wormscene.hpp"

class Yacht {
public:
    struct Helm {
        float power = 0.0f, rudder = 0.0f;   // -1..1: more or less of it; to port (below 0) or starboard
        bool boost = false;
    };

    bool start();
    void stop();
    // Put somewhere, under way, sailing straight on for `hold` seconds before she thinks of anything else.
    void put(mc::Vec3 at, float yaw, float hold);
    // `alone`: nobody steers, she keeps near the worms and off them by herself.
    void step(float dt, WormScene& scene, const Helm& helm, bool alone);
    void draw(const WormEye& eye, WormScene& scene, const std::function<void(unsigned, const mc::Mat4&)>& use, int height);

    mc::Vec3 out(mc::Vec3 local) const { return turned_.apply(local); }   // a direction of hers in the world
    mc::Vec3 helmEye() const;                                             // where the captain's eyes are, in her axes
    mc::Vec3 where() const { return {static_cast<float>(x_), y_, static_cast<float>(z_)}; }
    const mc::Basis& basis() const { return turned_; }
    float yaw() const { return yaw_; }
    float speed() const { return v_; }
    bool captain = true;   // to be seen at the wheel (not by himself)

private:
    void build();
    double x_ = 0.0, z_ = 0.0;
    float y_ = 2.6f, vy_ = 0.0f, slope_ = 0.0f, heel_ = 0.0f, yaw_ = 0.0f, rate_ = 0.0f, v_ = 24.0f, power_ = 0.75f, rudder_ = 0.0f, pitch_ = 0.0f, roll_ = 0.0f, tack_ = 1.0f, hold_ = 0.0f, spin_ = 0.0f;
    mc::Basis turned_;
    struct Mark { mc::Vec2 at; double born; float strength; };
    std::vector<Mark> wake_;
    std::vector<mc::world::worm::Spray::Drop> drops_;
    std::size_t next_ = 0;
    double clock_ = 0.0;   // the clock at her last step
    float owed_ = 0.0f, owedTouch_ = 0.0f;
    static constexpr int kTouch = 18;   // places along her belly that are watched for the sea
    float wet_[kTouch] = {};             // how deep each was
    mc::Rng rng_{77u};
    mc::gfx::Mesh hull_, sails_, man_;
    unsigned program_ = 0, sprayVao_ = 0, sprayVbo_ = 0;
};
