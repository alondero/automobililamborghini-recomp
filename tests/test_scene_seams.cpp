// Scene-builder guest-call o32 ABI: each wrapper forwards a0..a3 to its
// native in order and returns a sign-extended word in v0.
#include "lambo_guest_calls.h"
#include <array>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <vector>

namespace {
using Call = std::array<uint32_t, 4>;
std::vector<Call> calls;
uint32_t answer;
uint8_t memory[4];
void note(uint32_t id, uint32_t a = 0, uint32_t b = 0, uint32_t c = 0) { calls.push_back({id, a, b, c}); }
}

extern "C" {
void lambo_rt_probe_emitter_begin(uint8_t* rdram, uint32_t emitter) { note(1, emitter, rdram == memory); }
void lambo_rt_probe_emitter_end(uint8_t* rdram, uint32_t emitter) { note(2, emitter, rdram == memory); }
void lambo_interpolation_object_begin(uint8_t*, uint32_t object) { note(3, object); }
void lambo_interpolation_object_end(uint8_t*) { note(4); }
int32_t lambo_no_lod_car_distance(int32_t distance) {
    note(5, static_cast<uint32_t>(distance));
    return static_cast<int32_t>(answer);
}
void lambo_no_lod_draw_distance(uint8_t*) { note(6); }
uint32_t lambo_no_lod_scenery_guard(uint8_t*, uint32_t authored) { note(7, authored); return answer; }
uint32_t lambo_no_lod_pvs_entry(uint8_t*, uint32_t authored, uint32_t slot) { note(8, authored, slot); return answer; }
uint32_t lambo_no_lod_pvs_more(uint8_t*, uint32_t authored, uint32_t next) { note(9, authored, next); return answer; }
uint32_t lambo_no_lod_seg_list_clamp(uint8_t*, uint32_t count) { note(10, count); return answer; }
void lambo_rain_road(uint8_t*, uint32_t segment) { note(11, segment); }
void lambo_rain_spray(uint8_t*, unsigned body) { note(12, body); }
int lambo_wdc_near_row(uint8_t*) { note(13); return static_cast<int>(answer); }
int32_t lambo_wdc_row_residual(uint8_t*, uint32_t segment, unsigned axis) {
    note(14, segment, axis);
    return static_cast<int32_t>(answer);
}
}

namespace {
bool check(void (*wrapper)(uint8_t*, recomp_context*), Call expected, bool returns) {
    for (uint32_t value : {0u, 1u, 0x7fffffffu, 0x80000001u, 0xffffffffu}) {
        recomp_context ctx{};
        // Guest registers hold sign-extended words; wrappers use the low word.
        ctx.r4 = static_cast<gpr>(static_cast<int32_t>(0x8022ffc0u));
        ctx.r5 = static_cast<gpr>(static_cast<int32_t>(0xfffffffeu));
        ctx.r2 = 0x1234;
        answer = value;
        calls.clear();
        wrapper(memory, &ctx);
        if (calls.size() != 1 || calls[0] != expected) return false;
        const gpr want = returns ? static_cast<gpr>(static_cast<int32_t>(value)) : static_cast<gpr>(0x1234);
        if (ctx.r2 != want) return false;
    }
    return true;
}
}

int main() {
    const uint32_t a0 = 0x8022ffc0u, a1 = 0xfffffffeu;
    const bool ok =
        check(lambo_scene_begin, {1, 0x80009ac0u, 1, 0}, false) &&
        check(lambo_scene_end, {2, 0x80009ac0u, 1, 0}, false) &&
        check(lambo_scene_object_begin, {3, 0xffc0u, 0, 0}, false) &&
        check(lambo_scene_object_end, {4, 0, 0, 0}, false) &&
        check(lambo_scene_object_distance, {5, a0, 0, 0}, true) &&
        check(lambo_scene_visibility_begin, {6, 0, 0, 0}, false) &&
        check(lambo_scene_scenery, {7, a0, 0, 0}, true) &&
        check(lambo_scene_row_entry, {8, a0, a1, 0}, true) &&
        check(lambo_scene_row_more, {9, a0, a1, 0}, true) &&
        check(lambo_scene_drawn_slot, {10, a0, 0, 0}, true) &&
        check(lambo_scene_road, {11, a0, 0, 0}, false) &&
        check(lambo_scene_spray, {12, 0xffc0u, 0, 0}, false) &&
        check(lambo_scene_near_row, {13, 0, 0, 0}, true) &&
        check(lambo_scene_row_residual, {14, a0, a1, 0}, true);
    if (!ok) return EXIT_FAILURE;
    std::cout << "PASS scene builder guest-call o32 ABI\n";
}
