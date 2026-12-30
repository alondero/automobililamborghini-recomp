// Runs the colour functions of ScenePostPS.hlsl and the curves of rt64_scene_post.h on the CPU.
// tests/test_post_process_shaders.py puts the shader's own Filmic and Vibrant functions below this
// vector shim. Only what they use is provided.
#define HLSL_CPU
#include "src/shared/rt64_scene_post.h"
#include <cstdio>
#include <initializer_list>
#include <limits>
using namespace interop;

struct float3 { float r, g, b; float3() = default; float3(float r, float g, float b) : r(r), g(g), b(b) { } };
static float dot(float3 l, float3 r) { return l.r * r.r + l.g * r.g + l.b * r.b; }
static float max(float l, float r) { return std::fmax(l, r); }
static float min(float l, float r) { return std::fmin(l, r); }
static float3 max(float3 v, float s) { return {max(v.r, s), max(v.g, s), max(v.b, s)}; }
static float3 grey(float v) { return {v, v, v}; }
static float3 lerp(float3 a, float3 b, float t) {
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
}
static float3 saturate(float3 v) {
    return {min(max(v.r, 0.0f), 1.0f), min(max(v.g, 0.0f), 1.0f), min(max(v.b, 0.0f), 1.0f)};
}

// PRODUCTION_SHADER

static int failures = 0;
#define CHECK(c) do { if (!(c)) { if (++failures < 20) printf("FAILED: %s (line %d)\n", #c, __LINE__); } } while (0)
static bool near(float a, float b, float tolerance) { return std::fabs(a - b) <= tolerance; }
static bool shown(float3 v) {
    for (float x : {v.r, v.g, v.b}) if (!(x >= 0.0f && x <= 1.0f)) return false; // Also false for NaN.
    return true;
}

int main() {
    // Linear light from 0 to 100: far more than a frame with a glow holds.
    float filmicLast = -1.0f, vibrantLast = -1.0f, highlightLast = 0.0f;
    for (int i = 0; i <= 200000; i++) {
        const float x = (i <= 100000) ? i / 100000.0f : 1.0f + (i - 100000) * 99.0f / 100000.0f;
        const float3 filmic = Filmic(grey(x)), vibrant = Vibrant(grey(x));
        CHECK(shown(filmic) && shown(vibrant));
        CHECK(filmic.g >= filmicLast - 1e-5f && vibrant.g >= vibrantLast - 1e-5f);
        // Grey stays grey.
        CHECK(near(filmic.r, filmic.g, 0.004f) && near(filmic.b, filmic.g, 0.004f));
        CHECK(near(vibrant.r, vibrant.g, 0.001f) && near(vibrant.b, vibrant.g, 0.001f));
        filmicLast = filmic.g;
        vibrantLast = vibrant.g;
        const float highlight = postHighlight(x, 0.9f) * x;
        CHECK(highlight >= highlightLast - 1e-6f && highlight <= x);
        if (x <= 0.65f) CHECK(highlight == 0.0f);
        highlightLast = highlight;
    }
    CHECK(near(Filmic(grey(0)).g, 0.0f, 0.004f) && near(Vibrant(grey(0)).g, 0.0f, 0.001f));
    CHECK(near(filmicLast, 1.0f, 0.004f) && near(Vibrant(grey(1)).g, 1.0f, 0.001f));
    // White in the game, such as a road line in the sun, must not turn grey.
    CHECK(Filmic(grey(1)).g > 0.85f);

    // Strong and odd colours stay on the display, and keep their order of channels.
    for (float r : {0.0f, 0.02f, 0.5f, 1.0f, 8.0f, 100.0f})
        for (float g : {0.0f, 0.02f, 0.5f, 1.0f, 8.0f, 100.0f})
            for (float b : {0.0f, 0.02f, 0.5f, 1.0f, 8.0f, 100.0f}) {
                const float3 filmic = Filmic({r, g, b}), vibrant = Vibrant({r, g, b});
                CHECK(shown(filmic) && shown(vibrant));
                if (r > g) CHECK(filmic.r >= filmic.g - 0.001f && vibrant.r >= vibrant.g - 0.001f);
                if (b > g) CHECK(filmic.b >= filmic.g - 0.001f && vibrant.b >= vibrant.g - 0.001f);
            }

    // Red paint: Filmic softens it, Vibrant does not, and a dull colour gets richer.
    const float3 dull = {postDecode(0.5f), postDecode(0.45f), postDecode(0.4f)}, rich = Vibrant(dull);
    CHECK(rich.r / rich.b > 0.5f / 0.4f);

    // Bad input gives a displayable result.
    CHECK(shown(Filmic(grey(-5.0f))) && shown(Vibrant(grey(-5.0f))));
    for (int i = 0; i <= 255; i++) CHECK(near(postEncode(postDecode(i / 255.0f)), i / 255.0f, 0.0005f));
    // Whatever a pixel holds, the glow gets a finite light that is not negative.
    const float endless = std::numeric_limits<float>::infinity(), broken = std::numeric_limits<float>::quiet_NaN();
    for (float x : {broken, -broken, endless, -endless, -1.0f, -0.999999f, 0.0f, 0.5f, 1e30f}) {
        const float light = postLight(x);
        CHECK(light >= 0.0f && light <= 64.0f);
        CHECK(1.0f / (1.0f + light) > 0.0f);
    }
    CHECK(postLight(0.5f) == 0.5f && postLight(broken) == 0.0f && postLight(endless) == 64.0f);
    if (failures) printf("%d checks failed\n", failures);
    return failures ? 1 : 0;
}
