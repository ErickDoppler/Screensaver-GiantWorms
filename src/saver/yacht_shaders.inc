// The yacht's shaders (worm_skin.glsl and the sea's common part go in front: sky, air, done, seaHeight).

const char* kYachtVert = R"(
layout(location = 0) in vec3 aAt;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aUV;
layout(location = 3) in vec4 aKind;
uniform mat4 uPlace, uJoint[8];
uniform vec3 uRel, uYachtAt;   // the eye from her, where she is
uniform float uPixel, uBelly;
out vec3 vRel; out vec3 vLocal; out vec3 vNormal; out vec2 vUV; out float vOwn;
flat out int vStuff;
void main() {
    int j = int(aKind.y + 0.5);
    vStuff = int(aKind.x + 0.5);
    vec3 p = (uJoint[j] * vec4(aAt, 1.0)).xyz, n = mat3(uJoint[j]) * aNormal;
    if (vStuff == 6) {   // a sail: out to leeward, its slope with it
        float b = aKind.w / 255.0 * uBelly;
        p.x += b;
    } else if (aKind.w > 0.5) {   // a wire is never thinner than a pixel, and not there at all where it would be far too thick
        float r = aKind.w * 0.0005, px = length(mat3(uPlace) * p - uRel) * uPixel;
        p += n * (px * 0.55 > 9.0 * r && vStuff != 5 ? -r : max(px * 0.55 - r, 0.0));
    }
    vLocal = p;
    vRel = mat3(uPlace) * p - uRel;
    vNormal = mat3(uPlace) * n;
    vUV = aUV; vOwn = aKind.z;
    gl_Position = uViewProj * vec4(vRel, 1.0);
}
)";

const char* kYachtFrag = R"(
in vec3 vRel; in vec3 vLocal; in vec3 vNormal; in vec2 vUV; in float vOwn;
flat in int vStuff;
uniform mat4 uPlace;
uniform vec3 uRel, uYachtAt, uDial;
uniform float uPixel;
uniform int uBlips;
uniform vec4 uBlip[16];
out vec4 frag;
// How much of a pixel a line covers: `wide` of every `every`, metres.
float seam(float x, float every, float wide, float px) {
    float d = abs(fract(x / every + 0.5) - 0.5) * every;
    float c = clamp((min(d + 0.5 * px, 0.5 * wide) - max(d - 0.5 * px, -0.5 * wide)) / px, 0.0, 1.0);
    return mix(c, wide / every, smoothstep(0.4, 0.9, px / every));
}
float band(float x, float a, float b, float px) { return clamp((x - a) / px + 0.5, 0.0, 1.0) * clamp((b - x) / px + 0.5, 0.0, 1.0); }
// Planks of mahogany under varnish: `a` along them, `b` across.
vec3 mahogany(float a, float b, float wide, float px) {
    float row = floor(b / wide), cut = floor(a / 3.1 + wormHash(vec2(row, 3.0)) * 7.0);
    float sees = clamp(wide / (px * 2.0) - 1.0, 0.0, 1.0);
    float one = mix(0.5, wormHash(vec2(row, cut)), sees);
    float grain = mix(0.5, wormNoise(vec2(a * 1.7 + row * 9.1, b * 70.0)), clamp(0.014 / px - 0.6, 0.0, 1.0)) * 0.6 + 0.4 * mix(0.5, wormNoise(vec2(a * 0.55, b * 17.0 + row)), clamp(0.06 / px - 0.6, 0.0, 1.0));
    vec3 c = mix(vec3(0.030, 0.006, 0.002), vec3(0.150, 0.040, 0.011), clamp(0.20 + 0.60 * one + 0.90 * (grain - 0.5), 0.0, 1.0));
    return c * (1.0 - 0.55 * seam(b, wide, 0.004, px));
}
vec3 neon(int k) { return k == 0 ? vec3(0.10, 0.95, 1.0) : k == 1 ? vec3(1.0, 0.13, 0.62) : vec3(1.0, 0.55, 0.16); }
// A number's worth of light on a round dial: its marks, its needle.
vec3 dial(vec2 p, int k, float px) {
    float r = length(p), a = atan(p.x, p.y), value = k == 0 ? uDial.x : k == 1 ? uDial.y : uDial.z, e = px * 1.2;
    vec3 c = vec3(0.030, 0.020, 0.012) + vec3(1.0, 0.50, 0.14) * 0.10 * (1.0 - r * 0.6);
    float full = k == 1 ? 3.14159 : 2.35, at = k == 1 ? (value - 0.5) * 6.28318 : (value * 2.0 - 1.0) * full;
    if (abs(a) < full + 0.03) {
        float step_ = full / 12.0, mark = abs(fract(a / step_ + 0.5) - 0.5) * step_ * r, big = abs(fract(a / (step_ * 3.0) + 0.5) - 0.5) * step_ * 3.0 * r;
        c += vec3(1.0, 0.62, 0.24) * 1.1 * max((1.0 - smoothstep(0.012, 0.012 + e, mark)) * band(r, 0.80, 0.90, e), (1.0 - smoothstep(0.022, 0.022 + e, big)) * band(r, 0.68, 0.90, e));
    }
    vec2 d = vec2(sin(at), cos(at));
    float along_ = dot(p, d), off = abs(dot(p, vec2(d.y, -d.x)));
    float needle = (1.0 - smoothstep(0.030 * (1.0 - along_ * 0.8), 0.030 * (1.0 - along_ * 0.8) + e, off)) * band(along_, -0.18, 0.78, e);
    c = mix(c, vec3(1.6, 0.22, 0.10), needle);
    c = mix(c, vec3(0.16, 0.12, 0.07), 1.0 - smoothstep(0.10, 0.10 + e, r));
    return c;
}
// The tube: rings, what stands in the sea, a sweep that takes six seconds (nothing on it blinks).
vec3 tube(vec2 p, float px) {
    float r = length(p), e = px * 1.2, on = 0.05;
    for (int k = 1; k <= 3; ++k) on += 0.20 * (1.0 - smoothstep(0.006, 0.006 + e, abs(r - float(k) * 0.31)));
    on += 0.13 * (1.0 - smoothstep(0.005, 0.005 + e, min(abs(p.x), abs(p.y))));
    float behind = fract((atan(p.x, p.y) - uCalm * 1.05) / -6.28318);
    on += 0.22 * pow(1.0 - behind, 5.0);
    for (int i = 0; i < uBlips; ++i) {
        vec2 at = uBlip[i].xy;
        float far_ = length(at), size = max(uBlip[i].z, 0.045);
        if (far_ > 0.94) at *= 0.94 / far_;
        on += (0.35 + 0.75 * uBlip[i].w) * (1.0 - smoothstep(size * 0.6, size + e, length(p - at)));
    }
    on += 0.7 * (1.0 - smoothstep(0.025, 0.025 + e, r));
    return vec3(0.16, 1.0, 0.42) * on * (1.0 - 0.35 * r * r) + vec3(0.004, 0.018, 0.010);
}
// How much of a thing `size` metres across can be drawn: it goes smoothly before it is finer than the pixels (nothing crawls).
float fine(float size, float px) { return clamp(size / (px * 2.5) - 0.6, 0.0, 1.0); }
float noise3(vec3 p) {
    vec3 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    vec2 a = i.xy + i.z * vec2(37.0, 17.0), b = a + vec2(37.0, 17.0);
    return mix(mix(mix(wormHash(a), wormHash(a + vec2(1.0, 0.0)), f.x), mix(wormHash(a + vec2(0.0, 1.0)), wormHash(a + vec2(1.0, 1.0)), f.x), f.y),
               mix(mix(wormHash(b), wormHash(b + vec2(1.0, 0.0)), f.x), mix(wormHash(b + vec2(0.0, 1.0)), wormHash(b + vec2(1.0, 1.0)), f.x), f.y), f.z);
}
// A groove's depth 0..1: `x` across boards `every` wide, the groove `wide`, its sides sloped.
float groove(float x, float every, float wide, float px) {
    float d = abs(fract(x / every + 0.5) - 0.5) * every;
    return (1.0 - smoothstep(0.25 * wide, 0.5 * wide + px, d)) * fine(wide * 1.6, px);
}
// Planks: `a` along, `b` across. Each a little crowned and set its own depth, the joints sunk, the grain raised.
float planks(float a, float b, float wide, float deep, float px) {
    float row = floor(b / wide), t = fract(b / wide), end = a + wormHash(vec2(row, 3.0)) * 7.0 * 3.1;
    float h = (0.20 * sin(t * 3.14159) + 0.35 * (wormHash(vec2(row, 11.0)) - 0.5)) * deep * fine(wide, px);
    h -= deep * max(groove(b, wide, 0.022, px), groove(end, 3.1, 0.016, px));
    h += deep * 0.16 * (wormNoise(vec2(a * 4.0 + row * 9.1, b * 120.0)) - 0.5) * fine(0.012, px);
    return h;
}
// The height, in metres, of what is laid out along a surface's own coordinates.
float relief(vec2 q, int own, float px) {
    if (vStuff == 0) return planks(q.x, q.y, 0.105, 0.007, px);
    if (vStuff == 11) return planks(q.x, q.y, 0.14, 0.006, px);
    if (vStuff == 1) return planks(q.x * 0.0 + q.y, q.x, 0.062, 0.005, px);
    if (vStuff == 7) {   // cushions: puffed between their seams, pinched at them
        float t = abs(fract(q.x / 0.28) - 0.5) * 2.0;
        return (0.035 * sqrt(max(1.0 - t * t * t * t, 0.0)) - 0.006 * groove(q.x, 0.28, 0.03, px)) * fine(0.14, px);
    }
    if (vStuff == 6) {   // laminate sailcloth: taped seams standing on it, battens in their pockets, creases out of the clew
        float foot = own == 0 ? 10.3 : own == 1 ? 8.7 : 7.6;
        vec2 clew = q - vec2(foot, 0.0);
        float far_ = max(length(clew), 0.3), a = atan(clew.y, -clew.x + 0.001);
        float h = 0.006 * groove(q.x, 0.62, 0.07, px) + (own == 0 ? 0.030 * groove(q.y - 2.0, 4.1, 0.20, px) : 0.0);
        h += 0.035 * (wormNoise(vec2(a * 9.0, far_ * 0.35)) - 0.5) * smoothstep(12.0, 2.0, far_) * fine(0.5, px);
        h += 0.022 * (wormNoise(q * vec2(0.9, 2.3)) - 0.5) * fine(0.45, px);
        return h;
    }
    return 0.0;
}
// The height of what goes through the solid: grain, pebbles, weave, wear.
float body(vec3 p, float px) {
    if (vStuff == 7) return 0.0022 * (noise3(p * 90.0) - 0.5) * fine(0.012, px) + 0.006 * (noise3(p * 17.0) - 0.5) * fine(0.06, px);
    if (vStuff == 2) {   // woven carbon: tows over and under
        vec2 q = vec2(p.x + p.y * 0.7, p.z + p.y * 0.7) / 0.024;
        float over = mod(floor(q.x) + floor(q.y), 2.0);
        return 0.0016 * sin(fract(over > 0.5 ? q.x : q.y) * 3.14159) * fine(0.024, px);
    }
    if (vStuff == 3 || vStuff == 12) return 0.0007 * (noise3(p * 70.0) - 0.5) * fine(0.014, px) + 0.0016 * (noise3(p * 14.0) - 0.5) * fine(0.07, px);
    if (vStuff == 10) return 0.004 * sin((p.x + p.y + p.z) * 260.0) * fine(0.024, px);
    if (vStuff == 13) return 0.004 * (noise3(p * 60.0) - 0.5) * fine(0.017, px) + 0.014 * (noise3(p * 11.0) - 0.5) * fine(0.09, px);
    return 0.0;
}
void main() {
    vec3 world = uYachtAt + uRel + vRel, v = normalize(-vRel), n = normalize(vNormal);
    if (vStuff == 6) n = normalize(cross(dFdx(vRel), dFdy(vRel)));
    if (dot(n, v) < 0.0) n = -n;
    // Where the surface's own coordinates run (asked before anything is thrown away).
    vec2 q = vStuff == 0 ? vec2(vUV.x, vOwn / 64.0) : vUV;
    vec3 dp1 = dFdx(vRel), dp2 = dFdy(vRel);
    vec2 dq1 = dFdx(q), dq2 = dFdy(q);
    if (world.y < seaHeight(world.xz)) discard;
    float d = length(vRel), px = d * uPixel / max(dot(n, v), 0.25);
    vec3 flat_ = n;
    float cavity = 1.0;
    if (vStuff <= 1 || vStuff == 6 || vStuff == 7 || vStuff == 11) {
        int who = int(vOwn + 0.5);
        vec3 a = cross(dp2, n), b = cross(n, dp1);
        vec3 along_ = a * dq1.x + b * dq2.x, across = a * dq1.y + b * dq2.y;
        if (dot(along_, along_) > 1e-20 && dot(across, across) > 1e-20) {
            along_ = normalize(along_);
            across = normalize(across);
            float e = max(px * 0.7, 0.002), h = relief(q, who, px);
            float du = (relief(q + vec2(e, 0.0), who, px) - relief(q - vec2(e, 0.0), who, px)) / (2.0 * e);
            float dv = (relief(q + vec2(0.0, e), who, px) - relief(q - vec2(0.0, e), who, px)) / (2.0 * e);
            n = normalize(n - along_ * du - across * dv);
            if (vStuff != 6 && vStuff != 7) cavity = 1.0 - clamp(-h / 0.006, 0.0, 1.0) * 0.55;
        }
    }
    if (vStuff == 7 || vStuff == 2 || vStuff == 3 || vStuff == 12 || vStuff == 10 || vStuff == 13) {
        float e = max(px * 0.7, 0.0015), h = body(vLocal, px);
        vec3 g = vec3(body(vLocal + vec3(e, 0.0, 0.0), px), body(vLocal + vec3(0.0, e, 0.0), px), body(vLocal + vec3(0.0, 0.0, e), px)) - h;
        g = mat3(uPlace) * (g / e);
        n = normalize(n - (g - flat_ * dot(flat_, g)));
    }
    if (dot(n, v) < 0.05) n = normalize(n + v * (0.05 - dot(n, v)));
    vec3 albedo = vec3(0.05), emission = vec3(0.0);
    float rough = 0.6, metal = 0.0, coat = 0.0, alpha = 1.0;
    int own = int(vOwn + 0.5);
    if (vStuff == 0) {   // the hull: planks, a gold line, a white one, carbon below
        float under = vOwn / 64.0, y = vUV.y;
        albedo = mahogany(vUV.x, under, 0.105, px);
        coat = 1.0;
        float gold = band(under, 0.21, 0.235, px), white = band(y, -0.10, 0.03, px), black = 1.0 - clamp((y + 0.10) / px + 0.5, 0.0, 1.0);
        albedo = mix(albedo, vec3(0.34, 0.205, 0.050), gold);
        albedo = mix(albedo, vec3(0.20, 0.19, 0.17), white);
        albedo = mix(albedo, vec3(0.014, 0.016, 0.019), black);
        metal = gold;
        rough = mix(0.35, 0.42, black);
    } else if (vStuff == 11) {
        albedo = mahogany(vUV.x, vUV.y, 0.14, px);
        coat = 1.0;
        rough = 0.35;
    } else if (vStuff == 1) {   // teak, caulked
        float row = floor(vUV.x / 0.062);
        float tone = mix(0.5, wormHash(vec2(row, floor(vUV.y / 2.4 + wormHash(vec2(row, 1.0)) * 5.0))), clamp(0.062 / (px * 2.0) - 1.0, 0.0, 1.0));
        float grain = mix(0.5, wormNoise(vec2(vUV.x * 260.0, vUV.y * 3.0)), clamp(0.006 / px - 0.5, 0.0, 1.0));
        albedo = mix(vec3(0.055, 0.034, 0.018), vec3(0.165, 0.108, 0.058), clamp(0.15 + 0.70 * tone + 0.70 * (grain - 0.5), 0.0, 1.0)) * (0.72 + 0.55 * wormNoise(vec2(vUV.x * 2.3, vUV.y * 0.7)));
        albedo *= 1.0 - 0.88 * seam(vUV.x, 0.062, 0.006, px);
        rough = 0.62 + 0.25 * wormNoise(vUV * vec2(3.0, 1.0));
    } else if (vStuff == 2) {   // carbon
        albedo = vec3(0.020, 0.022, 0.026);
        rough = 0.30;
        coat = 0.6;
    } else if (vStuff == 3) {
        float worn = noise3(vLocal * 7.0) * 0.65 + noise3(vLocal * 31.0) * 0.35;
        albedo = mix(vec3(0.16, 0.095, 0.035), vec3(0.50, 0.315, 0.095), smoothstep(0.25, 0.75, worn));
        metal = 1.0;
        rough = 0.46 - 0.22 * worn;
    } else if (vStuff == 12) {
        float worn = noise3(vLocal * 9.0);
        albedo = vec3(0.22, 0.235, 0.255) * (0.65 + 0.70 * worn);
        metal = 1.0;
        rough = 0.42 - 0.18 * worn;
    } else if (vStuff == 4) {   // dark glass, a lamp burning behind it
        albedo = vec3(0.006, 0.007, 0.009);
        rough = 0.08;
        coat = 1.0;
        emission = vec3(1.0, 0.47, 0.15) * (own == 1 ? 0.24 - 0.10 * abs(vUV.y - 0.7) : 0.09);
        // Leaded panes, unevenly lit by what burns inside.
        float bars = max(seam(vUV.x, 0.24, 0.026, px), seam(vUV.y, 0.31, 0.026, px));
        emission *= (0.25 + 1.20 * wormNoise(vUV * vec2(4.0, 2.6)) * wormNoise(vUV * 11.0 + 3.0) + 0.35 * fine(0.02, px) * (noise3(vLocal * 45.0) - 0.5)) * (1.0 - 0.92 * bars);
        albedo = mix(albedo, vec3(0.16, 0.10, 0.035), bars);
        metal = bars;
        rough = mix(rough, 0.45, bars);
    } else if (vStuff == 5) {
        vec3 c = neon(own);
        emission = own == 2 ? c * 0.75 : c * 1.0 + 0.18;
    } else if (vStuff == 7) {
        albedo = vec3(0.105, 0.052, 0.028) * (0.70 + 0.60 * noise3(vLocal * 6.0));
        rough = 0.48;
        albedo *= 1.0 - 0.55 * seam(vUV.x, 0.28, 0.018, px);
    } else if (vStuff == 8) {
        emission = dial(vUV, own, px / (own == 2 ? 0.052 : 0.085));
        albedo = vec3(0.01);
        rough = 0.15;
    } else if (vStuff == 9) {
        emission = tube(vUV, px / 0.138) * 0.55;
        albedo = vec3(0.01);
        rough = 0.12;
    } else if (vStuff == 10) {
        albedo = vec3(0.05, 0.052, 0.058);
    } else if (vStuff == 13) {
        albedo = vec3(0.018, 0.021, 0.031);
        rough = 0.7;
    }
    // The light there is: the sea's from below, the sky's, the pale one through the cloud; and her own lamps.
    vec3 key = normalize(vec3(0.5, 0.62, 0.35));
    float lit = max(dot(n, key), 0.0);
    vec3 light = mix(SEA * 0.75, vec3(0.20, 0.25, 0.33), n.y * 0.5 + 0.5) + vec3(0.80, 0.88, 1.0) * lit * 0.95;
    vec3 lamp = vec3(0.0);
    if (vStuff != 6) {
        vec3 nl = transpose(mat3(uPlace)) * n;
        vec3 a = vec3(0.0, 2.75, 5.7) - vLocal, b = vec3(0.0, 11.5, -3.3) - vLocal;
        lamp = vec3(1.0, 0.55, 0.22) * (vLocal.z > 5.4 ? max(dot(nl, normalize(a)), 0.0) * 1.5 / (0.6 + dot(a, a)) : 0.0) + vec3(1.0, 0.80, 0.55) * max(dot(nl, normalize(b)), 0.0) * 14.0 / (10.0 + dot(b, b)) * (vLocal.y < 11.0 ? 1.0 : 0.0);
    }
    if (vStuff != 6) light *= cavity * (0.62 + 0.38 * smoothstep(-0.4, 0.9, flat_.y));
    vec3 c = albedo * (1.0 - metal * 0.8) * (light + lamp * 0.7);
    vec3 r = reflect(-v, n), h = normalize(key + v);
    float f = pow(1.0 - clamp(dot(n, v), 0.0, 1.0), 5.0);
    vec3 env = r.y > 0.0 ? sky(r) + vec3(0.14, 0.17, 0.21) * smoothstep(-0.1, 0.8, r.y) : mix(sky(vec3(r.x, 0.0, r.z)), SEA * 0.30, clamp(-r.y * 3.0, 0.0, 1.0));
    vec3 f0 = mix(vec3(0.04), albedo, metal);
    float shine = coat > 0.0 ? 0.08 + 0.20 * smoothstep(0.35, 0.75, noise3(vLocal * 2.6)) : rough, a2 = pow(max(shine, 0.10), 3.0), dn = pow(max(dot(n, h), 0.0), 2.0) * (a2 - 1.0) + 1.0;
    c += (env + lamp * 0.2) * (f0 + (1.0 - f0) * f) * (1.0 - shine) * (1.0 - shine) * 1.15 * cavity;
    c += vec3(0.80, 0.88, 1.0) * lit * f0 * min(a2 / (3.14 * dn * dn), 6.0) * 0.5;
    if (vStuff == 6) {
        // Laid cloth: light through it as much as on it, its threads fanning out of the corners, battens, and an old sun on the big one.
        vec2 p = vUV;
        float foot = own == 0 ? 10.3 : own == 1 ? 8.7 : 7.6;
        vec2 clew = p - vec2(foot, 0.0);
        float fan = seam(atan(clew.y, -clew.x + 0.001), 0.045, 0.006, px / max(length(clew), 0.3)) * smoothstep(17.0, 5.0, length(clew)), up = seam(p.x, 0.62, 0.02, px);
        float batten = own == 0 ? seam(p.y - 2.0, 4.1, 0.07, px) : 0.0;
        vec3 cloth = own == 2 ? vec3(0.21, 0.22, 0.23) : vec3(0.125, 0.120, 0.112);
        cloth *= 0.80 + 0.40 * wormNoise(p * vec2(0.8, 1.9));
        float weave = fine(0.05, px);
        cloth *= 1.0 + weave * 0.16 * (seam(p.x + p.y * 0.55, 0.11, 0.022, px) + seam(p.x - p.y * 0.55, 0.11, 0.022, px) - 0.4);
        cloth *= 1.0 - 0.35 * fan - 0.16 * up - 0.5 * batten;
        vec3 through = vec3(0.26, 0.31, 0.40) + SEA * 0.22 * exp(-p.y / 14.0) + vec3(0.80, 0.88, 1.0) * 0.42 * abs(dot(n, key));
        // (the folds catch the pale light from one side)
        c = cloth * through * (0.55 + 0.80 * max(dot(n, key), 0.0) + 0.30 * clamp(dot(n - flat_, key) * 4.0, -1.0, 1.0));
        c += sky(reflect(-v, n)) * pow(1.0 - clamp(dot(n, v), 0.0, 1.0), 3.0) * 0.9;
        alpha = own == 2 ? 0.86 : 0.92;
        // Her wires: a thin light along every batten.
        c += vec3(0.10, 0.95, 1.0) * 0.55 * (own == 0 ? seam(p.y - 2.06, 4.1, 0.025, px) : 0.0);
        if (own == 0) {
            vec2 q = (p - vec2(4.1, 12.6)) / 3.0;
            float in_ = 1.0 - smoothstep(1.0 - px / 3.0, 1.0 + px / 3.0, length(q));
            // (slits, wider the lower)
            float row = (0.25 - q.y) * 5.0, slit = q.y < 0.25 ? 1.0 - clamp((abs(fract(row) - 0.5) - (0.5 - 0.06 - 0.055 * row)) * 3.0 / (5.0 * px) * 3.0 + 0.5, 0.0, 1.0) : 1.0;
            in_ *= mix(1.0, slit, clamp(0.6 / (px * 2.0) - 0.5, 0.0, 1.0));
            c = mix(c, mix(vec3(1.0, 0.10, 0.45), vec3(1.0, 0.62, 0.10), smoothstep(-0.9, 0.9, q.y)) * (0.30 + 0.16 * wormNoise(p * vec2(1.3, 5.0))), in_);
        }
    }
    c += emission;
    frag = vec4(done(air(c, world)), alpha);
}
)";
