// Sense-of-speed chase-camera + FOV knobs (see lambo_config.h for the user-facing
// story). This file holds the float-bit shims that the guest source
// adapters call. Each knob is exposed as an extern "C" function returning IEEE-754 bits.
//
// The race cameras are guest source: guest/race_camera.c replaces func_80032450 and
// calls these shims through lambo_race_camera_distance and _height
// (docs/race-camera-source.md). The addresses below are in the original body.
// Its live path is L_800324C8 (verified via
// LAMBO_CAM_TRACE probes -- the classic chase math at L_800320xx never runs in a
// race):
//   eye.x/z = car + viewdir * (per-player s16 distance, e.g. 900)
//             -- distance consumer mul.s at 0x80032708 (scale site 1)
//   eye.y   = track anchor table entry + 300.0
//             -- height adder add.s at 0x80032780 (height site 1)
// The camera's starting position is set by guest/race_setup.c with an
// absolute eye = car - dir*900, carY+1000. Shared hooks preserve authored
// values outside player countdowns and driving, including this demo/attract camera.
//
// With all knobs at their defaults (1.0 / 1.0 / +0) every shim returns exactly
// what the ROM computed, so stock presentation is untouched.
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "lambo_camera_projection.h"
#include "lambo_config.h"
#include "lambo_log.h"
#include "lambo_replay_viewer.h"
#include "recomp.h"

namespace {

// USA ROM unitless s16 codes: state at 0x800CE6AC, phase at 0x800CE6B0,
// mode at 0x800CE6B4. MEM_H reads word-swapped RDRAM on the guest thread at
// each hook/consumer, so transitions and savestate loads cannot cache the gate.
// State 8 dispatches racing; phase 2 is countdown, 3 is driving; mode 4 is
// attract playback. Countdown uses the race settings to avoid a framing jump at GO.
// Evidence: docs/gyro-steering-research.md#local-guest-gate-evidence and
// docs/camera-sequences.md. Unlike input assists, this visual gate ignores
// pause/input suppression: pausing must not change the race's framing.
// Missing RAM fails closed. Replace fixed addresses with symbols when available.
bool overrides_allowed(uint8_t* rdram) {
    if (rdram == nullptr) return false;
    if (lambo::viewer::watching()) return true;
    const int phase = MEM_H(0, (gpr)(int32_t)0x800CE6B0u);
    return MEM_H(0, (gpr)(int32_t)0x800CE6ACu) == 8 &&
           (phase == 2 || phase == 3) &&
           MEM_H(0, (gpr)(int32_t)0x800CE6B4u) != 4;
}

unsigned int float_bits(double v) {
    float f = static_cast<float>(v);
    unsigned int b;
    std::memcpy(&b, &f, sizeof(b));
    return b;
}

// LAMBO_CAM_TRACE=1 logs value TRANSITIONS per knob -- a menu change must show up
// as a "-> <new value>" line within a frame or two of the click, which makes the
// knob -> hook -> camera chain directly observable. Same pattern as
// libultra_stubs.c's LAMBO_PAK_TRACE.
bool cam_trace() {
    static const bool on = [] {
        const char* e = std::getenv("LAMBO_CAM_TRACE");
        return e && e[0] == '1';
    }();
    return on;
}

void trace(const char* what, double v) {
    static int remaining = 25;
    if (!cam_trace() || remaining <= 0) return;
    --remaining;
    LAMBO_LOG("camera", "%s -> %.1f\n", what, v);
}

// Shared rescale helper: authored float bits * scale, tracing only actual changes.
unsigned int scaled_bits(unsigned int authored_bits, double scale, const char* tag,
                         double& last_scale) {
    float authored;
    std::memcpy(&authored, &authored_bits, sizeof(authored));
    if (scale != last_scale) {
        last_scale = scale;
        trace(tag, scale);
    }
    return float_bits(static_cast<double>(authored) * scale);
}

double g_dist_last = -1.0;
double g_height_last = -1.0;
// Bits of the scene-builder forward-view-cone cosine (a full double, NOT a
// float round-trip: stock must restore the ROM double bit-for-bit), recomputed
// alongside each guPerspective FOV so the cull cone tracks the rendered frustum
// (see lambo_view_cone_cos in lambo_camera_projection.h).
//
// One entry for each view, 1 to 4, because the view of each player widens with
// their own speed. Entry 0 is the last projection of any view.
struct Projection {
    std::atomic<float> sky_vertical_fov{40.0f};
    std::atomic<float> authored_sky_vertical_fov{40.0f};
    std::atomic<unsigned long long> view_cone_cos_bits{0x3FEC5A1CAC083127ull};
};
constexpr int kViews = 4;
Projection g_projections[kViews + 1];

// The view being built. USA ROM s16 at 0x800CE6A6, `viewport` in
// guest/guest_globals.h: 1 to 4 while the race draws a view. Read on the game
// thread at the time of the question, never cached; big-endian halfword through
// MEM_H. Missing RAM or any other value selects the last projection. Replacement:
// an argument on the guest calls that end here.
const Projection& current_projection(uint8_t* rdram) {
    const int view = rdram ? MEM_H(0, (gpr)(int32_t)0x800CE6A6u) : 0;
    return g_projections[view >= 1 && view <= kViews ? view : 0];
}

} // namespace

// Scale an authored length (float bits in, float bits out). Used at every site
// that multiplies an authored camera distance into an eye offset.
extern "C" unsigned int lambo_camera_scale_bits(unsigned int authored_bits, uint8_t* rdram) {
    if (!overrides_allowed(rdram)) return authored_bits;
    return scaled_bits(authored_bits, lambo::config::camera_distance_scale(),
                       "dist scale", g_dist_last);
}

// Scale the authored eye-height offset (float bits of float(s16 table value) in).
extern "C" unsigned int lambo_camera_height_bits(unsigned int authored_bits, uint8_t* rdram) {
    if (!overrides_allowed(rdram)) return authored_bits;
    return scaled_bits(authored_bits, lambo::config::camera_height_scale(),
                       "height scale", g_height_last);
}

// Degrees that the speed of this view's car adds to a 40 degree view; 0 with the
// setting off, outside a race and for a projection that several views share.
extern "C" float lambo_camera_speed_fov(int view);

// `view` is 1 to 4, or 0 for one projection that every view uses.
extern "C" unsigned int lambo_camera_fov_bits(unsigned int authored_bits, uint8_t* rdram, int view) {
    float authored;
    std::memcpy(&authored, &authored_bits, sizeof(authored));
    const bool allowed = overrides_allowed(rdram);
    const double watched = lambo::viewer::field_of_view();
    const double out = watched > 0 ? watched : allowed ? lambo_clamp_vertical_fov(
        static_cast<double>(authored) + lambo::config::camera_fov_add() +
        static_cast<double>(lambo_camera_speed_fov(view)) * authored / 40.0) : authored;
    // Always refresh projection companions, even when overrides are disabled:
    // the first scripted projection after racing must restore authored values.
    // Keep the scene builder's view-cone cosine in step with the rendered FOV
    // (lambo_scene_cone in lambo_scene_seams.cpp returns it). Stored as full
    // double bits: at stock the identity path returns kAuthoredViewConeCos, the
    // ROM constant bit-for-bit.
    const double cone_cos = lambo_view_cone_cos(
        kAuthoredViewConeCos, static_cast<double>(authored), out);
    unsigned long long dbits;
    std::memcpy(&dbits, &cone_cos, sizeof(dbits));
    for (int entry = 0; entry <= kViews; ++entry) {
        if (entry != 0 && view >= 1 && view <= kViews && entry != view) continue;
        Projection& projection = g_projections[entry];
        projection.authored_sky_vertical_fov.store(authored, std::memory_order_release);
        projection.sky_vertical_fov.store(static_cast<float>(out), std::memory_order_release);
        projection.view_cone_cos_bits.store(dbits, std::memory_order_release);
    }
    if (out != (double)authored) {
        static int remaining = 5;
        if (cam_trace() && remaining > 0) {
            --remaining;
            LAMBO_LOG("camera", "fov %.1f -> %.1f\n", (double)authored, out);
        }
    }
    return allowed ? float_bits(out) : authored_bits;
}

// The rear-view mirror is view 0 of guest/mirror_view.c, fixed to the car: no setting
// widens it. Its cone reaches its corners, with room for the parts of a wide object.
// The entry goes back to the last projection of a player's view after it.
extern "C" void lambo_camera_begin_mirror(float vertical_fov, float aspect) {
    constexpr double degree = 3.14159265358979323846 / 180.0, room = 5.0 * degree;
    const double half_height = std::tan(double(vertical_fov) * degree / 2);
    const double cone_cos = std::cos(std::atan(half_height * std::hypot(1.0, double(aspect))) + room);
    unsigned long long bits;
    std::memcpy(&bits, &cone_cos, sizeof(bits));
    g_projections[0].authored_sky_vertical_fov.store(vertical_fov, std::memory_order_release);
    g_projections[0].sky_vertical_fov.store(vertical_fov, std::memory_order_release);
    g_projections[0].view_cone_cos_bits.store(bits, std::memory_order_release);
}
extern "C" void lambo_camera_end_mirror(void) {
    const Projection& player = g_projections[1];
    g_projections[0].authored_sky_vertical_fov.store(player.authored_sky_vertical_fov.load(), std::memory_order_release);
    g_projections[0].sky_vertical_fov.store(player.sky_vertical_fov.load(), std::memory_order_release);
    g_projections[0].view_cone_cos_bits.store(player.view_cone_cos_bits.load(), std::memory_order_release);
}

// Consumers also gate against current guest state: a scene outside the race
// dispatcher may never call the FOV hooks. Strip the configured contribution
// without requiring a new projection, retaining the last authored sky FOV.
extern "C" float lambo_camera_sky_vertical_fov(uint8_t* rdram) {
    const Projection& projection = current_projection(rdram);
    if (!overrides_allowed(rdram)) {
        return projection.authored_sky_vertical_fov.load(std::memory_order_acquire);
    }
    return projection.sky_vertical_fov.load(std::memory_order_acquire);
}

// Double bits of the widened forward-view-cone cosine for the scene builder's
// segment cull (the answer of lambo_scene_cone in lambo_scene_seams.cpp).
extern "C" unsigned long long lambo_camera_view_cone_cos_bits(uint8_t* rdram) {
    if (!overrides_allowed(rdram)) return 0x3FEC5A1CAC083127ull;
    const unsigned long long bits = current_projection(rdram).view_cone_cos_bits.load(std::memory_order_acquire);
    static unsigned long long traced = 0;
    static int remaining = 400;
    if (cam_trace() && remaining > 0 && bits != traced) {
        // The FOV and the cone that go with it, for tools/run_game_scenario.py.
        double v, before;
        std::memcpy(&v, &bits, sizeof(v));
        std::memcpy(&before, &traced, sizeof(before));
        if (std::abs(v - before) >= 0.002) {
            traced = bits;
            --remaining;
            LAMBO_LOG("camera", "view cone cos=%.6f fov=%.3f\n", v,
                      double(current_projection(rdram).sky_vertical_fov.load(std::memory_order_acquire)));
        }
    }
    return bits;
}

// DIAGNOSTIC (LAMBO_CAM_TRACE): called from the func_80032450 race-camera body
// right before it stores eye.y, with the player index and the computed eye.y.
extern "C" void lambo_camera_probe(unsigned int idx, float ey) {
    static int remaining = 40;
    static unsigned frame = 0;
    if (!cam_trace() || remaining <= 0) return;
    if (++frame % 60 != 1) return; // ~once a second at 60 VI/s
    --remaining;
    LAMBO_LOG("camera", "probe idx=%u eye.y=%.1f\n", idx, ey);
}

// DIAGNOSTIC (LAMBO_CAM_TRACE): route mapper -- logs the FIRST arrival at each
// hooked address id, revealing which bodies of func_80032450 a race executes.
extern "C" void lambo_camera_route(unsigned int id) {
    static bool seen[1024] = {};
    static int logged = 0;
    if (!cam_trace() || id >= 1024 || seen[id] || logged >= 64) return;
    seen[id] = true;
    ++logged;
    LAMBO_LOG("camera", "route %u\n", id);
}

// DIAGNOSTIC (LAMBO_CAM_TRACE): called at func_80032450 ENTRY with the camera-mode
// gate halfword (0x800CE6B0), the current player index (0x800CE6AA) and the current
// eye globals straight from RDRAM. Logs sparsely, to establish what actually drives
// the race camera: a moving eye triple means these globals ARE the camera.
extern "C" void lambo_camera_entry_probe(unsigned int gate, unsigned int idx,
                                         float ex, float ey, float ez) {
    static int remaining = 60;
    static unsigned n = 0;
    if (!cam_trace() || remaining <= 0) return;
    ++n;
    if (n > 4 && (n % 120) != 1) return; // then ~every 2 s
    --remaining;
    LAMBO_LOG("camera", "entry #%u gate=%u idx=%u eye=(%.1f, %.1f, %.1f)\n",
              n, gate, idx, ex, ey, ez);
}


// Optional transition evidence from the top-level dispatcher, including scenes
// that never visit a camera/FOV hook. Same guest-thread s16 layout as the gate.
extern "C" void lambo_camera_sequence_probe(uint8_t* rdram) {
    if (!cam_trace() || rdram == nullptr) return;
    const int state = MEM_H(0, (gpr)(int32_t)0x800CE6ACu);
    const int phase = MEM_H(0, (gpr)(int32_t)0x800CE6B0u);
    const int mode = MEM_H(0, (gpr)(int32_t)0x800CE6B4u);
    static int last_state = -999, last_phase = -999, last_mode = -999;
    if (state == last_state && phase == last_phase && mode == last_mode) return;
    last_state = state;
    last_phase = phase;
    last_mode = mode;
    LAMBO_LOG("camera", "sequence state=%d phase=%d mode=%d overrides=%d\n",
              state, phase, mode, overrides_allowed(rdram));
}
