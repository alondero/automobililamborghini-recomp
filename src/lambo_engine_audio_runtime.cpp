// SPDX-License-Identifier: GPL-3.0-or-later
#include "lambo_engine_audio.h"
#include "lambo_race_field.h"
#include "lambo_sound_runtime.h"
#include "lambo_vehicle.h"
#include "recomp.h"
#include "lambo_log.h"
#include <algorithm>
#include <bit>
#include <cstdlib>

namespace {
using namespace lambo::engine_audio;
gpr guest(uint32_t address) { return gpr(int32_t(address)); }

// Call sites are recognised by their arguments; see docs/engine-audio.md. The
// vehicle updater (guest/engine_update.c) sends pitch+volume with constant volume 18000 and the pan sentinel.
constexpr int player_update_volume = 0x4650;
constexpr uint32_t nearby_engine_id = 0x3f;           // func_800030F8, jal 0x80002A10/0x80002B00
constexpr uint32_t nearby_vehicle_addr = 0x8009869C;  // guest/symbols.ld current_vehicle
constexpr uint32_t model_descriptors = 0x8013D490;    // 24 bytes; first halfword = category

// Reads one validated vehicle into the control, or marks it unavailable so
// the synth derives engine speed from the cartridge pitch.
void sample_vehicle(uint8_t* rdram, uint32_t index_addr, int expected_channel, Control& c) {
    c.rpm = 0;
    c.throttle = -1;
    const int index = int16_t(MEM_H(0, guest(index_addr)));
    if (index < 0 || index >= LAMBO_VEHICLE_CAPACITY) return;
    const uint32_t base = LAMBO_VEHICLE_BASE + uint32_t(index) * sizeof(LamboVehicleRecord);
    const int channel = int16_t(MEM_H(offsetof(LamboVehicleRecord, channel), guest(base)));
    if (expected_channel > 0 ? channel != expected_channel : channel < 5 || channel > 16) return;
    const int category = uint16_t(MEM_H(offsetof(LamboVehicleRecord, category), guest(base)));
    if (category >= int(profile_count)) return;
    c.profile = category;
    const int rpm = int16_t(MEM_H(offsetof(LamboVehicleRecord, engine_speed), guest(base)));
    if (rpm > 0 && rpm < 12000) c.rpm = float(rpm);
    int limit = int16_t(MEM_H(0, guest(LAMBO_RACER_FIELD(channel, pace_whole))));
    if (limit <= 0) limit = 100;
    const int demand = int16_t(MEM_H(offsetof(LamboVehicleRecord, throttle_demand), guest(base)));
    c.throttle = std::clamp(float(demand) / float(limit), 0.0f, 1.0f);
}
}

// The guest's requests, in the order of guest/sound_effects.c.
enum Request { start_now, change, stop_playing, start_later };

// Called by guest/sound_effects.c on the game thread, only after the cartridge
// accepts a request. It passes (request, sound, pitch, volume, pan, fields,
// delay in microseconds) and plays its own sound at zero volume when this
// returns nonzero. See docs/engine-audio.md for evidence.
extern "C" void lambo_engine_sound(uint8_t* rdram, recomp_context* ctx) {
    const auto request = Request(uint32_t(ctx->r4));
    const int id = int32_t(ctx->r5);
    const uint32_t pitch_bits = uint32_t(ctx->r6);
    const int volume = int32_t(ctx->r7);
    const int pan = MEM_W(0x10, ctx->r29);
    const int fields = MEM_W(0x14, ctx->r29);
    const int delay = MEM_W(0x18, ctx->r29);
    ctx->r2 = 0;
    // The surroundings squeal in place of the cartridge's skid; stopping it changes nothing.
    if (request != stop_playing && lambo::sound::replaces(id)) { ctx->r2 = 1; return; }
    if (!enabled() || id < 0x3e || id > 0x41) return;
    const size_t voice = id - 0x3e;
    ctx->r2 = 1;
    if (request == stop_playing) { stop(voice); return; }
    const bool starting = request != change;
    unsigned flags = starting ? set_pitch | set_gain | set_pan : unsigned(fields);
    Control control;
    control.pitch = std::bit_cast<float>(pitch_bits);
    control.gain = float(volume) / 32767.0f * float(MEM_H(0, guest(0x800a2be2))) * 0.01f;
    control.pan = float(pan) / 127.0f;
    const char* site = "other";
    if (request == change && flags == (set_pitch | set_gain) && volume == player_update_volume && pan == 0xff) {
        site = "player";
        sample_vehicle(rdram, LAMBO_GUEST_CURRENT_VEHICLE_ADDR, int(voice) + 1, control);
        flags |= set_vehicle;
    } else if (uint32_t(id) == nearby_engine_id && (request == start_now ||
               (request == change && flags == (set_pitch | set_gain | set_pan)))) {
        site = "nearby";
        sample_vehicle(rdram, nearby_vehicle_addr, 0, control);
        flags |= set_vehicle;
    } else if (request == start_later) {
        // The race start (guest/race_setup.c) is the only delayed engine play.
        site = "race-start";
        // Before the first race update, the player's selected model names the car.
        const int model = int16_t(MEM_H(0, guest(LAMBO_GUEST_PLAYER_MODEL_CURSOR_ADDR +
                                                 uint32_t(voice) * LAMBO_GUEST_PLAYER_MODEL_CURSOR_STRIDE)));
        const int category = model >= 0 && model < 24
            ? uint16_t(MEM_H(0, guest(model_descriptors + uint32_t(model) * 24))) : -1;
        if (category < int(profile_count)) control.profile = category;
    }
    if (starting) start(voice, control, request == start_later ? float(delay) / 1000000 : 0);
    else publish(voice, flags, control);
    static const bool trace = std::getenv("LAMBO_ENGINE_AUDIO_TRACE") != nullptr;
    static unsigned updates[voice_count]{};
    if (trace && (starting || (++updates[voice] % 120 == 1))) {
        LAMBO_LOG("engine", "%s id=%02x site=%s flags=%u pitch=%.3f gain=%.3f pan=%.3f "
                  "rpm=%.0f throttle=%.2f car=%d pitch_rpm=%.0f\n",
                  starting ? "start" : "update", id, site, flags, control.pitch, control.gain,
                  control.pan, control.rpm, control.throttle, control.profile,
                  rpm_from_pitch(control.pitch, profile(control.profile).idle_rpm));
    }
}

extern "C" void lambo_engine_sound_reset(uint8_t*, recomp_context*) { lambo::engine_audio::stop_all(); }
