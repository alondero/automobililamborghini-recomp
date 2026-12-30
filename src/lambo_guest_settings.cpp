#include "lambo_guest_calls.h"

namespace lambo::config {
double menu_stick_sensitivity();
int arcade_checkpoint_bonus();
bool skip_copyright_screen();
}
extern "C" uint32_t lambo_vehicle_input_snapshot(uint32_t port, uint32_t kind);
extern "C" void lambo_vehicle_observe_native(uint8_t*, uint32_t, int32_t, uint32_t);
extern "C" unsigned lambo_ai_maneuver_cap(uint8_t* rdram);

// Called synchronously by guest menu code. No guest state crosses this seam.
extern "C" void lambo_get_menu_stick_sensitivity(uint8_t*, recomp_context* ctx) {
    ctx->f0.d = lambo::config::menu_stick_sensitivity();
}

// Extra seconds added at each Arcade checkpoint. Word results are sign-extended.
extern "C" void lambo_arcade_checkpoint_bonus(uint8_t*, recomp_context* ctx) {
    ctx->r2 = static_cast<gpr>(static_cast<int32_t>(lambo::config::arcade_checkpoint_bonus()));
}

// Asked when the game enters the copyright screen. Word results are sign-extended.
extern "C" void lambo_skip_copyright_screen(uint8_t*, recomp_context* ctx) {
    ctx->r2 = static_cast<gpr>(static_cast<int32_t>(lambo::config::skip_copyright_screen()));
}

extern "C" void lambo_vehicle_input(uint8_t*, recomp_context* ctx) {
    // o32 word results are sign-extended in the VR4300's 64-bit registers.
    // The compiled guest tests the analog flag using a signed branch.
    ctx->r2 = static_cast<int32_t>(lambo_vehicle_input_snapshot(
        static_cast<uint32_t>(ctx->r4), static_cast<uint32_t>(ctx->r5)));
}

extern "C" void lambo_vehicle_observe(uint8_t* rdram, recomp_context* ctx) {
    lambo_vehicle_observe_native(rdram, static_cast<uint32_t>(ctx->r4),
        static_cast<int32_t>(ctx->r5), static_cast<uint32_t>(ctx->r6));
}

// o32 word results are sign-extended in the VR4300's 64-bit registers.
extern "C" void lambo_ai_maneuver_cap_query(uint8_t* rdram, recomp_context* ctx) {
    ctx->r2 = static_cast<gpr>(static_cast<int32_t>(lambo_ai_maneuver_cap(rdram)));
}

// The port owns each controller's persistent Controller Pak, so records need
// no load/save questions and the game never has to ask for a Rumble Pak.
// docs/save-code-source.md.
extern "C" void lambo_is_pak_automatic(uint8_t*, recomp_context* ctx) {
    ctx->r2 = 1;
}
