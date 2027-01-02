// Host side of the ticks of guest/native_ticks.c. docs/native-tick-rate.md
#include "lambo_native_ticks.h"

#include <chrono>

#include "lambo_guest_calls.h"
#include "rt64_extended_gbi.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <timeapi.h>
#endif

namespace lambo::ticks {
namespace {
constexpr std::uint32_t kListEnd = 0x800A39CCu;         // display_list_cursor of guest/guest_globals.h
constexpr int kPicturesPerSecond = 60, kAsTheGameShows = 0xFFFF;

using Clock = std::chrono::steady_clock;
constexpr auto kHalfRetrace = std::chrono::microseconds(1'000'000 / 120);

bool rate_is_set = false;
Clock::time_point retrace;

// The main loop waits 1 ms at a time for the tick between two retraces. Windows makes that
// up to 15 ms unless a program asks for more, which SDL does only when it has a window.
void ask_for_fine_waits() {
#ifdef _WIN32
    [[maybe_unused]] static const auto asked = timeBeginPeriod(1);
#endif
}

gpr at(std::uint32_t address) { return static_cast<gpr>(static_cast<std::int32_t>(address)); }

// The renderer works out how long a picture lasts from the last few screen updates. That
// is too slow for a race that starts or stops to have ticks.
void tell_renderer(std::uint8_t* rdram, int pictures) {
    GfxCommand commands[2]{};
    gEXEnable(&commands[0]);
    gEXSetRefreshRate(&commands[1], pictures);
    std::int32_t& cursor = MEM_W(0, at(kListEnd));
    for (const GfxCommand& command : commands) {
        MEM_W(0, static_cast<gpr>(cursor)) = static_cast<std::int32_t>(command.values.word0);
        MEM_W(4, static_cast<gpr>(cursor)) = static_cast<std::int32_t>(command.values.word1);
        cursor += 8;
    }
}
} // namespace

void picture(std::uint8_t* rdram) {
    const int shift = MEM_W(0, at(kShift));
    share_of_picture = shift ? float(MEM_W(0, at(kNumber)) + 1) / float(1 << shift) : 1.0f;
    if (shift == 0 && !rate_is_set) return;
    rate_is_set = shift != 0;
    tell_renderer(rdram, rate_is_set ? kPicturesPerSecond : kAsTheGameShows);
}
} // namespace lambo::ticks

// With a0 set, a retrace has just come. Without, v0 tells whether half the time to the
// next one has passed.
extern "C" void lambo_half_retrace(std::uint8_t*, recomp_context* ctx) {
    using namespace lambo::ticks;
    const auto now = Clock::now();
    if (static_cast<std::int32_t>(ctx->r4) != 0) {
        ask_for_fine_waits();
        retrace = now;
    }
    ctx->r2 = now - retrace >= kHalfRetrace;
}
