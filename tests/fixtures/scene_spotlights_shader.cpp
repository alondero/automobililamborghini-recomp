// Runs the lamp functions of RT64's shaders on the CPU. tests/test_scene_spotlights.py puts the
// shaders' own functions below this vector shim. Only what they use is provided.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <limits>

typedef unsigned int uint;
struct float3 { float x, y, z; };
struct float4 { float3 xyz; float w; };
static float3 operator-(float3 a, float3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
static float3 operator*(float3 a, float b) { return {a.x * b, a.y * b, a.z * b}; }
static float3 operator/(float3 a, float b) { return {a.x / b, a.y / b, a.z / b}; }
static float dot(float3 a, float3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static float length(float3 v) { return std::sqrt(dot(v, v)); }
static float saturate(float v) { return std::fmin(std::fmax(v, 0.0f), 1.0f); }
static float lerp(float a, float b, float t) { return a + (b - a) * t; }
static uint min(uint a, uint b) { return a < b ? a : b; }
static bool undefined_ramp = false;
static float smoothstep(float from, float to, float x) {
    // HLSL and SPIR-V leave the result undefined unless the edges rise.
    if (!(from < to)) undefined_ramp = true;
    const float t = saturate((x - from) / (to - from));
    return t * t * (3 - 2 * t);
}
struct { struct { float4 positionRange[32], direction[32]; uint count; float sunShare; } spot; } FbParams;

// PRODUCTION_SHADER

static int failures = 0;
#define CHECK(c) do { if (!(c)) { if (++failures < 20) printf("FAILED: %s (line %d)\n", #c, __LINE__); } } while (0)

int main() {
    auto& spot = FbParams.spot;
    // A headlight at the origin that shines along +z.
    spot.positionRange[0] = {{0, 0, 0}, 75};
    spot.direction[0] = {{0, -0.045f, 1}, 0.91f};
    CHECK(SpotContribution(0, {0, 0, 10}) > 0.9f && SpotContribution(0, {0, 0, -10}) == 0);
    CHECK(SpotContribution(0, {0, 0, 80}) == 0 && SpotContribution(0, {30, 0, 10}) == 0);
    float last = 1;
    for (float far = 4; far < 80; far += 0.5f) {
        const float now = SpotContribution(0, {0, 0, far});
        CHECK(now <= last + 1e-5f && now >= 0);
        last = now;
    }
    CHECK(!undefined_ramp);

    // Whatever a lamp holds, a pixel gets a number and no undefined function is called.
    const float broken = std::numeric_limits<float>::quiet_NaN();
    for (float3 way : {float3{0, 0, 0}, float3{0, 0, 1e-30f}, float3{0, 0, 1}, float3{broken, 0, 0}})
        for (float range : {-1.0f, 0.0f, 2.0f, 3.0f, 3.5f, 75.0f, broken})
            for (float cone : {-1.0f, 0.0f, 0.91f, 1.0f, 1.5f, broken})
                for (float3 place : {float3{0, 0, 0}, float3{0, 0, 1}, float3{0, 0, 10}, float3{5, 1, 3}}) {
                    spot.positionRange[0].w = range;
                    spot.direction[0] = {way, cone};
                    const float light = SpotContribution(0, place);
                    CHECK(light >= 0 && light <= 1); // Also false for NaN.
                }
    CHECK(!undefined_ramp);

    // The lists have room for 32 lamps.
    for (uint count : {0u, 1u, 31u, 32u, 33u, 0xffffffffu}) {
        spot.count = count;
        CHECK(SpotLightCount() == std::min(count, 32u));
    }

    // From the sun's shadow to that of the headlights without a step.
    const float3 lamps = {0.5f, 0.6f, 0.7f};
    spot.sunShare = 0;
    CHECK(WithSunShadow(lamps, 0.2f, 0).x == lamps.x && WithSunShadow(lamps, 0.2f, 0).z == lamps.z);
    spot.sunShare = 1;
    CHECK(std::fabs(WithSunShadow({1, 1, 1}, 0.2f, 0).x - 0.2f) < 1e-6f);
    CHECK(std::fabs(WithSunShadow({1, 1, 1}, 0.2f, 1).x - 1) < 1e-6f); // nothing to see of it behind full fog
    float before = 0;
    for (int i = 100; i >= 0; --i) {
        spot.sunShare = float(i) / 100;
        const float now = WithSunShadow(lamps, 0.2f, 0).x;
        CHECK(now > before && now - before < 0.11f && now <= lamps.x + 1e-6f);
        before = now;
    }
    if (failures) printf("%d checks failed\n", failures);
    return failures ? 1 : 0;
}
