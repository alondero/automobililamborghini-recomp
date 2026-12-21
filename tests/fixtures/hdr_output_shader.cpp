// Runs the real HdrOutputPS.hlsl on the CPU. tests/test_hdr_output_curve.py appends it after this
// vector shim, turning swizzles such as .rgb into calls. Only what the shader uses is provided.
#define HLSL_CPU
#include "src/shared/rt64_hdr_output.h"
#include <cstdio>
#include <initializer_list>
using namespace interop;

struct int2 { int x, y; };
struct int3 { int x, y, z; int3(int2 v, int z) : x(v.x), y(v.y), z(z) { } };
struct float2 { float x, y; operator int2() const { return {int(x), int(y)}; } };
struct float3 { float r, g, b; float3() = default; float3(float r, float g, float b) : r(r), g(g), b(b) { } };
struct float4 {
    float r, g, b, a;
    float4() = default;
    float4(float r, float g, float b, float a) : r(r), g(g), b(b), a(a) { }
    float4(float3 v, float a) : r(v.r), g(v.g), b(v.b), a(a) { }
    float3 rgb() const { return {r, g, b}; }
    float2 xy() const { return {r, g}; }
};
static float3 operator*(float3 v, float s) { return {v.r * s, v.g * s, v.b * s}; }
static float3 operator/(float3 v, float s) { return {v.r / s, v.g / s, v.b / s}; }
static float3 operator+(float3 l, float3 r) { return {l.r + r.r, l.g + r.g, l.b + r.b}; }
static float dot(float3 l, float3 r) { return l.r * r.r + l.g * r.g + l.b * r.b; }
static float max(float l, float r) { return std::fmax(l, r); }
static float3 min(float3 v, float s) { return {std::fmin(v.r, s), std::fmin(v.g, s), std::fmin(v.b, s)}; }
static bool operator>(float4 v, float s) { return v.r > s || v.g > s || v.b > s || v.a > s; }
static bool any(bool value) { return value; }

struct Texture { float4 texel = {0, 0, 0, 0}; float4 Load(int3) const { return texel; } };
static HdrOutputCB gConstants;
static Texture gGame, gOverlay;

// PRODUCTION_SHADER

static int failures = 0;
#define CHECK(c) do { if (!(c)) { printf("FAILED: %s (line %d)\n", #c, __LINE__); ++failures; } } while (0)
static bool near(float a, float b, float tolerance) { return std::fabs(a - b) <= tolerance; }

static float4 shade(float3 game, float4 overlay, uint encoding) {
    gGame.texel = float4(game, 1.0f);
    gOverlay.texel = overlay;
    gConstants.encoding = encoding;
    return PSMain(float4(0.5f, 0.5f, 0.0f, 1.0f), float2{0.0f, 0.0f});
}
static float3 nitsOf(float3 game, float4 overlay = {0, 0, 0, 0}) {
    return shade(game, overlay, HDR_OUTPUT_ENCODING_SCRGB).rgb() * 80.0f;
}

int main() {
    gConstants = {200.0f, 1000.0f, 1.0f, 0};
    // White reaches the peak, middle grey and black stay where SDR puts them.
    CHECK(near(nitsOf({1, 1, 1}).g, 1000.0f, 0.1f));
    CHECK(near(nitsOf({0.5f, 0.5f, 0.5f}).g, 200.0f * hdrDecodeGamma(0.5f), 0.1f));
    CHECK(nitsOf({0, 0, 0}).g == 0.0f);

    // Expanding a highlight keeps the ratio between channels, and pure red paint is left alone.
    const float3 sky = nitsOf({0.9f, 0.95f, 1.0f});
    CHECK(sky.b > 200.0f && near(sky.r / sky.b, hdrDecodeGamma(0.9f), 0.001f));
    CHECK(near(nitsOf({1, 0, 0}).r, 200.0f, 0.1f));

    // BT.2087 for each primary: the 709 primary's share of every 2020 channel.
    const float3 primaries[3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    const float3 shares[3] = {{0.6274f, 0.0691f, 0.0164f}, {0.3293f, 0.9195f, 0.0880f}, {0.0433f, 0.0114f, 0.8956f}};
    gConstants.highlights = 0.0f;
    for (int i = 0; i < 3; i++) {
        const float4 pq = shade(primaries[i], {0, 0, 0, 0}, HDR_OUTPUT_ENCODING_HDR10);
        CHECK(near(pq.r, hdrEncodePQ(200.0f * shares[i].r), 0.0005f));
        CHECK(near(pq.g, hdrEncodePQ(200.0f * shares[i].g), 0.0005f));
        CHECK(near(pq.b, hdrEncodePQ(200.0f * shares[i].b), 0.0005f));
        CHECK(pq.a == 1.0f);
    }

    // The interface and the inspector blend with SRC_ALPHA / INV_SRC_ALPHA for color and
    // ONE / INV_SRC_ALPHA for alpha. Drawing to the cleared layer and composing must match drawing straight
    // to the game in SDR, for one translucent draw and for two stacked ones.
    const auto draw = [](float4 target, float3 color, float alpha) {
        const float3 rgb = color * alpha + target.rgb() * (1.0f - alpha);
        return float4(rgb, alpha + target.a * (1.0f - alpha));
    };
    const float3 game = {0.3f, 0.6f, 0.75f};
    for (float first : {0.0f, 0.25f, 0.5f, 1.0f}) {
        for (float second : {0.0f, 0.4f, 1.0f}) {
            const float3 panel = {0.1f, 0.2f, 0.9f}, text = {1.0f, 0.9f, 0.5f};
            const float4 layer = draw(draw({0, 0, 0, 0}, panel, first), text, second);
            const float4 direct = draw(draw(float4(game, 1.0f), panel, first), text, second);
            const float3 composed = nitsOf(game, layer);
            CHECK(near(hdrEncodeGamma(composed.r / 200.0f), direct.r, 0.001f));
            CHECK(near(hdrEncodeGamma(composed.g / 200.0f), direct.g, 0.001f));
            CHECK(near(hdrEncodeGamma(composed.b / 200.0f), direct.b, 0.001f));
        }
    }

    // An opaque menu over an expanded highlight stays at paper white.
    gConstants.highlights = 1.0f;
    CHECK(near(nitsOf({1, 1, 1}, {1, 1, 1, 1}).g, 200.0f, 0.1f));
    // A translucent one lets the highlight through, no brighter than without it.
    const float dimmed = nitsOf({1, 1, 1}, {0, 0, 0, 0.5f}).g;
    CHECK(near(dimmed, 1000.0f * hdrDecodeGamma(0.5f), 0.5f));
    return failures ? 1 : 0;
}
