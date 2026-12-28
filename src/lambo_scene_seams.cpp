// Host side of the guest calls of the scene builder (guest/scene_builder.c), the
// skid marks and the smoke (guest/skid_marks.c, guest/smoke.c).
// Arguments arrive in a0..a3; word results are sign-extended in v0, as the
// VR4300's 64-bit registers hold them. Contracts: docs/scene-builder-source.md.
#include "lambo_guest_calls.h"

extern "C" {
void lambo_rt_probe_emitter_begin(uint8_t* rdram, uint32_t emitter);
void lambo_rt_probe_emitter_end(uint8_t* rdram, uint32_t emitter);
void lambo_interpolation_object_begin(uint8_t* rdram, uint32_t object);
void lambo_interpolation_lamp_begin(uint8_t* rdram, uint32_t object);
void lambo_interpolation_object_end(uint8_t* rdram);
int32_t lambo_no_lod_car_distance(int32_t distance);
unsigned long long lambo_camera_view_cone_cos_bits(uint8_t* rdram);
float lambo_no_lod_radius(float authored, int circuit, int players);
uint32_t lambo_no_lod_scenery_guard(uint8_t* rdram, uint32_t authored);
uint32_t lambo_no_lod_pvs_entry(uint8_t* rdram, uint32_t authored, uint32_t slot);
uint32_t lambo_no_lod_pvs_more(uint8_t* rdram, uint32_t authored, uint32_t next);
uint32_t lambo_no_lod_seg_list_clamp(uint8_t* rdram, uint32_t count);
void lambo_rain_road(uint8_t* rdram, uint32_t segment);
void lambo_rain_spray(uint8_t* rdram, unsigned body);
int lambo_wdc_near_row(uint8_t* rdram);
int32_t lambo_wdc_row_residual(uint8_t* rdram, uint32_t segment, unsigned axis);
}

namespace {
// Diagnostic spans are keyed by the USA entry address of the builder.
constexpr uint32_t kSceneEmitter = 0x80009AC0u;
uint32_t arg(gpr value) { return static_cast<uint32_t>(value); }
gpr word(uint32_t value) { return static_cast<gpr>(static_cast<int32_t>(value)); }
}

extern "C" void lambo_scene_begin(uint8_t* rdram, recomp_context*) {
    lambo_rt_probe_emitter_begin(rdram, kSceneEmitter);
}

extern "C" void lambo_scene_end(uint8_t* rdram, recomp_context*) {
    lambo_rt_probe_emitter_end(rdram, kSceneEmitter);
}

// The emitter's USA entry address in a0.
extern "C" void lambo_emitter_begin(uint8_t* rdram, recomp_context* ctx) {
    lambo_rt_probe_emitter_begin(rdram, arg(ctx->r4));
}

extern "C" void lambo_emitter_end(uint8_t* rdram, recomp_context* ctx) {
    lambo_rt_probe_emitter_end(rdram, arg(ctx->r4));
}

extern "C" void lambo_scene_object_begin(uint8_t* rdram, recomp_context* ctx) {
    lambo_interpolation_object_begin(rdram, static_cast<uint16_t>(ctx->r4));
}

extern "C" void lambo_scene_lamp_begin(uint8_t* rdram, recomp_context* ctx) {
    lambo_interpolation_lamp_begin(rdram, static_cast<uint16_t>(ctx->r4));
}

extern "C" void lambo_scene_object_end(uint8_t* rdram, recomp_context*) {
    lambo_interpolation_object_end(rdram);
}

extern "C" void lambo_scene_object_distance(uint8_t*, recomp_context* ctx) {
    ctx->r2 = word(static_cast<uint32_t>(lambo_no_lod_car_distance(static_cast<int32_t>(ctx->r4))));
}

// Authored radius in f12, circuit in a1 and player count in a2; the radius to use in f0.
extern "C" void lambo_scene_radius(uint8_t*, recomp_context* ctx) {
    ctx->f0.fl = lambo_no_lod_radius(ctx->f12.fl, static_cast<int32_t>(ctx->r5), static_cast<int32_t>(ctx->r6));
}

// The cosine to use in f0. The authored value in f12 is not read: the camera has
// its own copy of that ROM constant (kAuthoredViewConeCos) and answers with it, or
// with the value for the field of view that it last set.
extern "C" void lambo_scene_cone(uint8_t* rdram, recomp_context* ctx) {
    ctx->f0.u64 = lambo_camera_view_cone_cos_bits(rdram);
}

extern "C" void lambo_scene_road(uint8_t* rdram, recomp_context* ctx) {
    lambo_rain_road(rdram, arg(ctx->r4));
}

extern "C" void lambo_scene_scenery(uint8_t* rdram, recomp_context* ctx) {
    ctx->r2 = word(lambo_no_lod_scenery_guard(rdram, arg(ctx->r4)));
}

extern "C" void lambo_scene_row_entry(uint8_t* rdram, recomp_context* ctx) {
    ctx->r2 = word(lambo_no_lod_pvs_entry(rdram, arg(ctx->r4), arg(ctx->r5)));
}

extern "C" void lambo_scene_row_more(uint8_t* rdram, recomp_context* ctx) {
    ctx->r2 = word(lambo_no_lod_pvs_more(rdram, arg(ctx->r4), arg(ctx->r5)));
}

extern "C" void lambo_scene_row_residual(uint8_t* rdram, recomp_context* ctx) {
    ctx->r2 = word(static_cast<uint32_t>(lambo_wdc_row_residual(rdram, arg(ctx->r4), arg(ctx->r5))));
}

extern "C" void lambo_scene_near_row(uint8_t* rdram, recomp_context* ctx) {
    ctx->r2 = word(static_cast<uint32_t>(lambo_wdc_near_row(rdram)));
}

extern "C" void lambo_scene_drawn_slot(uint8_t* rdram, recomp_context* ctx) {
    ctx->r2 = word(lambo_no_lod_seg_list_clamp(rdram, arg(ctx->r4)));
}

extern "C" void lambo_scene_spray(uint8_t* rdram, recomp_context* ctx) {
    lambo_rain_spray(rdram, static_cast<uint16_t>(ctx->r4));
}
