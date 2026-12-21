// The sea, sky and light round the worm (shaders/worm_skin.glsl goes in front of every one of them).

const char* kCommon = R"(
uniform mat4 uViewProj;   // turned and projected only
uniform vec3 uEye;
// The eye as two parts, taken off a place one after the other: a float kilometres out moves in steps that shake whatever is near, seen from a headset.
uniform vec3 uAnchor, uHead;
vec4 project(vec3 w) { return uViewProj * vec4((w - uAnchor) - uHead, 1.0); }
uniform float uTime;   // the clock
uniform float uCalm;   // for what must not flash when the clock runs ten times as fast: ripples, bubbles, lamps
uniform float uFade;
// Where a body goes through the surface (world/worm.hpp, Contact): x, z, its radius there, how white; then bubbles, seconds since it touched, how far
// the water is lifted, how far out it is white; then which way it slants.
const int HITS = 16;
uniform int uHits;
uniform vec4 uHit[HITS], uHit2[HITS];
uniform vec2 uHit3[HITS];
const vec3 SEA = vec3(0.055, 0.31, 1.0);
vec3 sky(vec3 d) {
    float up = clamp(d.y, 0.0, 1.0);
    vec3 c = mix(vec3(0.020, 0.036, 0.060), vec3(0.008, 0.010, 0.016), pow(up, 0.45));
    return c + SEA * 0.12 * exp(-up * 11.0) + vec3(0.02, 0.025, 0.03) * smoothstep(0.1, 0.6, up);
}
vec3 air(vec3 c, vec3 at) {
    vec3 w = at - uEye;
    float d = length(w), y = max(0.5 * (at.y + uEye.y), 0.0);
    float t = exp(-d / 550000.0 * exp(-y / 5000.0));
    return mix(sky(normalize(vec3(w.x, max(w.y, 0.0), w.z))), c, t);
}
vec3 done(vec3 c) {
    c *= 1.15;
    c = (c * (2.51 * c + 0.03)) / (c * (2.43 * c + 0.59) + 0.14);
    return pow(clamp(c, 0.0, 1.0), vec3(1.0 / 2.2)) * uFade;
}
// How far from where a body stands in the water, in metres, a slanting one standing in a longer hole.
float around(int i, vec2 p) {
    vec2 d = p - uHit[i].xy;
    return length(d - uHit3[i] * dot(d, uHit3[i]));
}
// The sea's height: its swell, the water lifted by what comes up under it, the collar round what goes through, and the rings that go out from that at the
// speed such long waves have.
float seaHeight(vec2 p) {
    float h = 5.0 * sin(dot(p, vec2(0.0093, 0.0051)) - uCalm * 0.32) + 3.5 * sin(dot(p, vec2(-0.0071, 0.0128)) - uCalm * 0.379 + 1.7) + 2.2 * sin(dot(p, vec2(0.0230, -0.0120)) - uCalm * 0.505 + 4.0);
    for (int i = 0; i < uHits; ++i) {
        float m = around(i, p);
        if (m > 16000.0) continue;
        float r = uHit[i].z, age = uHit2[i].y;
        h += uHit2[i].z * 0.26 * uWormR * exp(-m * m / (0.9 * uWormR * uWormR));
        if (age <= 0.0) continue;
        h += 0.055 * uWormR * uHit[i].w * smoothstep(0.0, 6.0, age) * exp(-pow((m - 1.10 * r) / (0.16 * uWormR), 2.0)) * smoothstep(0.0, 1.0, r);
        float front = 24.0 * age + r;
        h += (34.0 * exp(-age / 110.0) * smoothstep(0.0, 12.0, age) + 4.0 * uHit[i].w) * (0.35 + 0.65 * exp(-m / 4000.0)) * smoothstep(front + 900.0, front - 900.0, m) * smoothstep(0.5 * r, 1.3 * r + 50.0, m) * sin(m * 0.0065 - age * 0.2525);
    }
    return h;
}
)";

const char* kWormVert = R"(
layout(location = 0) in vec3 aAt;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aUV;
layout(location = 3) in vec4 aKind;
out vec3 vWorld; out vec3 vNormal; out vec3 vRight; out vec3 vBack; out vec2 vUV; out vec2 vDeep; out float vWet;
flat out int vPart;
void main() {
    wormPlace(aAt, aNormal, int(aKind.y + 0.5), vWorld, vNormal, vRight, vBack, vWet);
    vWet = wormWater(vWet);
    vUV = aUV; vDeep = aKind.zw / 255.0; vPart = int(aKind.x + 0.5);
    gl_Position = project(vWorld);
}
)";
const char* kWormFrag = R"(
in vec3 vWorld; in vec3 vNormal; in vec3 vRight; in vec3 vBack; in vec2 vUV; in vec2 vDeep; in float vWet;
flat in int vPart;
out vec4 frag;
void main() {
    // (far off the sea is flat, and the depths too coarse to hide what is under it: cut it there instead)
    if (vWorld.y < -400.0 || (vWorld.y < -15.0 && distance(vWorld.xz, uEye.xz) > 30000.0)) discard;
    vec3 v = normalize(uEye - vWorld), n = normalize(vNormal);
    float px = length(uEye - vWorld) * 0.0008;
    vec3 across = normalize(vRight), along = normalize(vBack);
    {   // for an eye: the way its lens's own two coordinates run
        vec3 dp1 = dFdx(vWorld), dp2 = dFdy(vWorld);
        vec2 du1 = dFdx(vUV), du2 = dFdy(vUV);
        vec3 nm = dot(n, v) < 0.0 ? -n : n, a = cross(dp2, nm), b = cross(nm, dp1);
        vec3 tx = a * du1.x + b * du2.x, ty = a * du1.y + b * du2.y;
        if (vPart == 8 && dot(tx, tx) > 0.0 && dot(ty, ty) > 0.0) across = normalize(tx), along = normalize(ty);
    }
    WormSkin s = wormSkin(vPart, vUV, vDeep.x, vDeep.y, px, n, across, along, vWet, v, uCalm);
    n = s.normal;
    // The sea's light from below, what there is of a sky, a pale light through the cloud.
    vec3 key = normalize(vec3(0.5, 0.62, 0.35));
    float low = exp(-max(vWorld.y, 0.0) / 9000.0);
    vec3 light = mix(SEA * (0.50 + 0.9 * low), vec3(0.16, 0.20, 0.27), n.y * 0.5 + 0.5) + vec3(0.75, 0.86, 1.0) * max(dot(n, key), 0.0) * 0.80;
    // (down between the plates comes little of either)
    float open = vPart <= 1 ? 1.0 - 0.88 * smoothstep(0.10, 0.90, vDeep.x) : 1.0;
    vec3 c = s.albedo * (1.0 - s.metal * 0.5) * light * open;
    vec3 r = reflect(-v, n);
    float f = pow(1.0 - clamp(dot(n, v), 0.0, 1.0), 5.0);
    vec3 f0 = mix(vec3(0.04), s.albedo * 3.0 + 0.06, s.metal);
    vec3 env = r.y > 0.0 ? sky(r) + vec3(0.10, 0.12, 0.15) * smoothstep(0.0, 0.8, r.y) : mix(sky(vec3(r.x, 0.0, r.z)), SEA * 0.24, clamp(-r.y * 3.0, 0.0, 1.0));
    c += env * (f0 + (1.0 - f0) * f) * (1.0 - s.rough) * 1.6 * open;
    vec3 h = normalize(key + v);
    float a2 = pow(s.rough, 4.0), dn = pow(max(dot(n, h), 0.0), 2.0) * (a2 - 1.0) + 1.0;
    c += vec3(0.75, 0.86, 1.0) * max(dot(n, key), 0.0) * f0 * min(a2 / (3.14 * dn * dn), 12.0) * 0.6;
    c += uWormSheen * s.sheen * pow(1.0 - clamp(dot(n, v), 0.0, 1.0), 3.0) * 0.13;
    c += s.emission;
    if (vPart == 8) {   // the wet of an eye: sea and cloud bent over it, and two points of light
        vec3 m = reflect(-v, n);
        float wet_ = 0.10 + 0.90 * pow(1.0 - clamp(dot(n, v), 0.0, 1.0), 4.0);
        vec3 seen = mix(SEA * 0.22, vec3(0.34, 0.44, 0.60), smoothstep(-0.04, 0.16, m.y)) * (1.0 - 0.55 * smoothstep(0.30, 0.90, m.y));
        seen *= 0.55 + 0.90 * wormNoise(m.xz * 4.0 + vec2(m.y * 3.0, uCalm * 0.01));
        c += seen * (0.02 + 0.75 * wet_) * s.sheen;
        c += vec3(1.0, 0.96, 0.90) * (pow(max(dot(m, key), 0.0), 600.0) * 4.0 + pow(max(dot(m, normalize(vec3(-0.6, 0.30, -0.45))), 0.0), 1500.0) * 2.5) * s.sheen;
    }
    frag = vec4(done(air(c, vWorld)), 1.0);
}
)";
const char* kDripVert = R"(
layout(location = 0) in vec3 aAt;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec3 aOwn;   // how wide, its number, what it hangs on
uniform int uMist;                   // the fine part of the same water, which the air holds up longer
out vec2 vAt; out float vAge; out float vWhole; out vec3 vWorld;
flat out float vOwn;
const int ROWS = 22;
void main() {
    vec3 at = aAt, normal = aNormal, n, n2;
    int joint = int(aOwn.z + 0.5);
    if (joint > 0) { at = (uWormJoint[joint] * vec4(at, 1.0)).xyz; normal = mat3(uWormJoint[joint]) * normal; }
    float gives = 0.35 + 0.9 * fract(aOwn.y * 7.13);   // some lips give much, some next to nothing
    float most = uMist == 1 ? 48.0 : mix(13.0, 30.0, aOwn.y), fall = uMist == 1 ? 13.0 + 6.0 * aOwn.y : 46.0 + 26.0 * fract(aOwn.y * 3.7);
    int row = gl_VertexID / 2;
    float t = float(row) / float(ROWS - 1), side = (gl_VertexID & 1) == 0 ? -1.0 : 1.0, age = most * pow(t, 1.25);
    float since, since2;
    vec3 w = wormString(at, normal, fall, age, n, since), w2 = wormString(at, normal, fall, age + 0.4, n2, since2);
    vAt = vec2(side, t); vAge = age; vOwn = aOwn.y;
    // What leaves the top side runs down over the body first. (`since` is the lip's when this water left it: the same two minutes for every part.)
    vWhole = wormWater(since - age) * smoothstep(0.75, 0.15, n.y) * gives;
    vec3 along = w2 - w, to = normalize(uEye - w), across = cross(normalize(along + vec3(0.0, -1e-3, 0.0)), to);
    across /= max(length(across), 0.15);
    w += across * side * aOwn.x * (uMist == 1 ? 1.0 + 4.5 * t : 0.7 + 2.4 * t) * 0.5;
    vWorld = w;
    gl_Position = project(w);
}
)";
const char* kDripFrag = R"(
in vec2 vAt; in float vAge; in float vWhole; in vec3 vWorld;
flat in float vOwn;
uniform int uMist;
out vec4 frag;
void main() {
    float a;
    if (uMist == 1) a = 0.30 * wormFbm(vec2(vAt.x * 1.6 + vOwn * 43.0, (uTime - vAge) * 0.22 + vOwn * 9.0)) * (1.0 - smoothstep(0.15, 1.0, abs(vAt.x))) * min(vWhole, 1.0) * smoothstep(1.0, 9.0, vAge);
    else a = 0.85 * wormStream(vAt.x, vAge, min(vWhole * 1.25, 1.0), vOwn, uTime);
    a *= (1.0 - smoothstep(0.60, 1.0, vAt.y)) * smoothstep(-10.0, 60.0, vWorld.y);
    if (a < 0.004) discard;
    vec3 c = vec3(0.20, 0.27, 0.34) + SEA * (0.16 + 0.30 * exp(-max(vWorld.y, 0.0) / 5000.0));
    frag = vec4(done(air(c, vWorld)), a);
}
)";
// What is thrown up: every drop on its own way, as it left the water, against the air.
const char* kSprayVert = R"(
layout(location = 0) in vec4 aBorn;   // where, when
layout(location = 1) in vec4 aGo;     // how fast, how big
layout(location = 2) in vec4 aOwn;    // the fastest it falls, its life, its number
out vec2 vAt; out float vOwn; out float vFade; out vec3 vWorld; out float vLong;
flat out float vSmall;   // the yacht's: it lives at the surface
void main() {
    int k = gl_VertexID;
    vec2 q = vec2(k == 1 || k == 3 ? 1.0 : -1.0, k >= 2 ? 1.0 : -1.0);
    float age = uTime - aBorn.w, t = age / max(aOwn.y, 0.01), kk = 9.81 / aOwn.x;
    vAt = q; vOwn = aOwn.z; vFade = 0.0; vWorld = vec3(0.0); vLong = 1.0; vSmall = aOwn.w;
    gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
    if (age < 0.0 || t >= 1.0) return;
    vec3 end = WORM_WIND + vec3(0.0, -aOwn.x, 0.0), c = aBorn.xyz + wormFlight(aGo.xyz, aOwn.x, age), v = end + (aGo.xyz - end) * exp(-kk * age);
    bool mist = aOwn.x < 20.0;
    float size = aGo.w * (mist ? 0.7 + 2.3 * t : 0.45 + 1.5 * t);
    vec3 to = normalize(uEye - c), u = v - to * dot(v, to);
    float quick = length(u);
    vLong = mist ? 1.0 : 1.0 + min(quick / 38.0, 2.2);
    u = mist || quick < 1.0 ? vec3(0.0, 1.0, 0.0) : u / quick;
    vec3 r = normalize(cross(u, to));
    u = cross(to, r);
    vWorld = c + (r * q.x + u * q.y * vLong) * size;
    vFade = smoothstep(0.0, 0.10, t) * (1.0 - smoothstep(0.50, 1.0, t)) * (mist ? 0.38 : 0.62);
    gl_Position = project(vWorld);
}
)";
const char* kSprayFrag = R"(
in vec2 vAt; in float vOwn; in float vFade; in vec3 vWorld; in float vLong;
flat in float vSmall;
out vec4 frag;
void main() {
    vec2 p = vec2(vAt.x, vAt.y * vLong);
    float a = (1.0 - smoothstep(0.15, 1.0, length(vAt) + 0.55 * (wormFbm(p * 2.3 + vOwn * 90.0) - 0.5))) * vFade;
    a *= smoothstep(0.22, 0.75, wormFbm(p * 4.5 + vOwn * 310.0)) * 1.25;
    a *= vSmall > 0.5 ? 1.0 : smoothstep(-12.0, 35.0, vWorld.y);
    if (a < 0.004) discard;
    // Lit from above and by the sea under it, darker in its thick.
    vec3 c = (vec3(0.22, 0.30, 0.38) + SEA * (0.12 + 0.45 * exp(-max(vWorld.y, 0.0) / 300.0))) * (0.42 + 1.05 * wormFbm(p * 1.7 + vOwn * 57.0) + 0.16 * vAt.y);
    frag = vec4(done(air(c, vWorld)), min(a, 0.9));
}
)";
const char* kSeaVert = R"(
layout(location = 0) in vec2 aAt;   // metres from under the eye, finer the nearer
out vec3 vWorld; out vec2 vSlope;
void main() {
    vec2 p = aAt + uEye.xz;
    float far_ = length(aAt), e = max(far_ * 0.006, 4.0), calm = 1.0 - smoothstep(25000.0, 60000.0, far_);
    float h = 0.0;
    vSlope = vec2(0.0);
    if (calm > 0.0) {
        h = seaHeight(p) * calm;
        vSlope = vec2(seaHeight(p + vec2(e, 0.0)) * calm - h, seaHeight(p + vec2(0.0, e)) * calm - h) / e;
    }
    vWorld = vec3(p.x, h, p.y);
    gl_Position = project(vWorld);
}
)";
const char* kSeaFrag = R"(
in vec3 vWorld; in vec2 vSlope;
out vec4 frag;
uniform int uWakes;
uniform vec4 uWake[48];
uniform vec3 uWakeRound;   // a circle that holds all of it
uniform float uGrain;      // radians to a pixel, whatever the lens
// The water the yacht has churned: wider and thinner the older.
float churned(vec2 q, float px) {
    float most = 0.0;
    if (length(q - uWakeRound.xy) > uWakeRound.z + px) return 0.0;
    for (int i = 0; i + 1 < uWakes; ++i) {
        vec2 a = uWake[i].xy, b = uWake[i + 1].xy - a, p = q - a;
        float t = clamp(dot(p, b) / max(dot(b, b), 0.01), 0.0, 1.0), age = mix(uWake[i].z, uWake[i + 1].z, t), wide = 2.6 + 0.55 * age;
        float m = length(p - b * t);
        if (m > wide + px) continue;
        // (thinner than a pixel, it is paler, but from however far it does not vanish)
        most = max(most, mix(uWake[i].w, uWake[i + 1].w, t) * exp(-age / 28.0) * (1.0 - smoothstep(0.35 * wide, wide + px, m)) * clamp(3.0 * wide / (wide + px), 0.45, 1.0));
    }
    if (most <= 0.0) return 0.0;
    // Its lace where that can be seen; farther off, as much white as the lace would have covered.
    float near_ = clamp(2.3 / (px * 2.0) - 0.5, 0.0, 1.0);
    float lace = near_ > 0.0 ? smoothstep(0.75 - 0.60 * most, 1.05 - 0.45 * most, wormFbm(q / 2.3)) : 0.0;
    return mix(min(most * 0.9, 1.0), lace, near_) * min(most * 2.0, 1.0);
}
// Bubbles coming up and bursting, each a ring that widens and goes: x the froth, y the light let through where it has burst.
vec2 bubbles(vec2 p, float px) {
    vec2 c = floor(p), f = fract(p) - 0.5;
    float a = wormHash(c + 5.3), b = wormHash(c * 1.7 + 23.0), t = uCalm * (0.10 + 0.10 * b) + a;
    float life = fract(t), n = floor(t);
    vec2 o = (vec2(wormHash(c + n * 3.1), wormHash(c + n * 7.7 + 40.0)) - 0.5) * 0.4;
    float r = 0.30 * sqrt(life) * (0.5 + 0.5 * b), d = length(f - o), w = max(0.05, px);
    float quiet = smoothstep(0.0, 0.12, life) * (1.0 - smoothstep(0.45, 1.0, life));
    return vec2(1.0 - smoothstep(0.0, w, abs(d - r)), 1.0 - smoothstep(r - w, r, d)) * quiet * clamp(0.25 / px, 0.0, 1.0);
}
void main() {
    vec3 v = normalize(uEye - vWorld);
    vec2 q = vWorld.xz;
    float d = length(uEye - vWorld), px = d * uGrain * 0.75 / max(v.y, 0.05);
    vec2 g = vSlope;
    float crest = 0.0, wave = 420.0;
    vec2 dir = vec2(0.8, 0.6);
    for (int i = 0; i < 9; ++i) {
        float w = clamp(wave / (px * 2.5) - 1.0, 0.0, 1.0);
        vec2 s = vec2(dot(q, dir), dot(q, vec2(-dir.y, dir.x)) * 0.45) / wave - vec2(uCalm * sqrt(1.56 * wave) / wave, 0.0) + float(i) * 7.1;
        float a = 1.0 - abs(wormNoise(s) * 2.0 - 1.0), b = 1.0 - abs(wormNoise(s + vec2(0.08, 0.0)) * 2.0 - 1.0);
        g += dir * (b - a) / 0.08 * 0.07 * w;
        crest += (a * a - 0.38) * 0.25 * w;
        dir = vec2(0.8 * dir.x - 0.6 * dir.y, 0.6 * dir.x + 0.8 * dir.y);
        wave *= 0.47;
    }
    vec3 n = normalize(vec3(-g.x, 1.0, -g.y));
    float lit = wormFbm(q / 5200.0);
    vec3 glow = mix(vec3(0.010, 0.085, 0.42), vec3(0.045, 0.36, 1.0), lit) * (0.04 + 0.45 * lit * lit * lit) * clamp(1.0 + 1.5 * crest, 0.25, 2.2);
    float foam = 0.0;
    for (int i = 0; i < uHits; ++i) {
        float m = around(i, q), patch_ = uHit2[i].w;
        if (m > patch_ * 5.0) continue;
        float out_ = exp(-pow(max(m - patch_ * 0.55, 0.0) / (patch_ * 0.55), 1.3));
        float thick = uHit[i].w * out_;
        vec2 drift = normalize(q - uHit[i].xy + 0.01) * uCalm * 1.5;   // (it spreads from where it is made)
        float lace = wormFbm((q - drift) / 190.0 + 3.0 * wormNoise(q / 400.0)) * 0.72 + 0.28 * mix(0.5, wormFbm((q - drift) / 21.0), clamp(21.0 / (px * 3.0) - 1.0, 0.0, 1.0));
        foam += smoothstep(0.80 - 0.62 * thick, 1.02 - 0.50 * thick, lace) * smoothstep(0.02, 0.25, thick);
        float boil = uHit2[i].x * out_;
        if (boil > 0.01) {
            vec2 big = bubbles(q / 330.0, px / 330.0), mid = bubbles(q / 130.0 + 17.0, px / 130.0), low = bubbles(q / 47.0 + 5.0, px / 47.0);
            foam += boil * (0.75 * big.x + 0.6 * mid.x + 0.45 * low.x);
            glow += SEA * boil * (0.30 + 0.5 * big.y + 0.35 * mid.y);
        }
        glow += SEA * 0.50 * thick;
    }
    if (d < 330000.0) foam += churned(q, px) * (0.30 + 0.45 * mix(0.5, wormFbm(q / 5.0), clamp(5.0 / (px * 2.0) - 0.5, 0.0, 1.0)));
    float f = 0.02 + 0.98 * pow(1.0 - max(dot(n, v), 0.14), 5.0);
    vec3 r = reflect(-v, n);
    vec3 c = glow * (1.0 - f) + sky(vec3(r.x, abs(r.y), r.z)) * f;
    c = mix(c, vec3(0.30, 0.43, 0.54) + SEA * 0.42, min(foam, 0.92));
    frag = vec4(done(air(c, vWorld)), 1.0);
}
)";
const char* kSkyVert = R"(
uniform vec3 uX, uY, uZ;
out vec3 vDir;
void main() {
    vec2 q = vec2(gl_VertexID == 1 ? 3.0 : -1.0, gl_VertexID == 2 ? 3.0 : -1.0);
    vDir = uX * q.x + uY * q.y + uZ;
    gl_Position = vec4(q, 1.0, 1.0);   // (at the very back: the far worms are farther than 0.9999 reaches)
}
)";
const char* kSkyFrag = R"(
in vec3 vDir;
out vec4 frag;
void main() {
    vec3 d = normalize(vDir);
    vec2 q = d.xz / max(d.y + 0.12, 0.05);
    float cloud = wormFbm(q * 1.4 + uCalm * 0.0006) * 0.7 + 0.3 * wormFbm(q * 5.0);
    vec3 c = sky(d) * mix(1.0, 0.45 + 1.15 * cloud, smoothstep(0.0, 0.15, d.y));
    frag = vec4(done(c), 1.0);
}
)";
