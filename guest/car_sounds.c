#include "race_world.h"

/* Recovered USA player car tire sounds: func_800256C0, runtime 0x80024AC0..
 * 0x80024C34 (ROM 0x256C0..0x25834), and func_80025834, 0x80024C34..
 * 0x8002562C (ROM 0x25834..0x2622C). The physics selects a surface for each
 * tire that spins or slides. This plays one sound per player from them: a
 * spinning rear tire comes first, then the lowest surface that slides.
 * Evidence and contracts: docs/race-helpers-source.md. */

#define NONE (-1)
#define surface_sound S16S(0x8008932cu)     /* player 1's; the next players follow */
#define sound S16_AT(0x800a2be6u)
#define rate F32_AT(0x800a2be8u)
#define spin F32_AT(0x800983b8u)
#define first_surface S16_AT(0x800987a0u)
#define second_surface S16_AT(0x800987e0u)
#define SPIN_RATE F64_AT(0x8008dc10u)       /* 0.05 */
#define SPIN_LIMIT F64_AT(0x8008dc18u)      /* 0.1 */
#define SPIN_CAPPED F32_AT(0x8008dc20u)     /* 0.1 */
#define SPIN_PITCH F64_AT(0x8008dc28u)      /* 0.56 */
#define SLIDE_PITCH F64_AT(0x8008dc30u)     /* 0.0004 */
#define SPIN_VOLUME 18431
#define SLIDE_VOLUME 16383
#define TUNNEL_ECHO 80
#define CHANGE_DELAY 4                      /* updates between two sounds */
#define PITCH_ONLY 1

void func_80066F84(s32 id, f32 pitch, s32 volume, s32 pan, s32 echo);   /* start */
void func_800671F8(s32 id, s32 fields, f32 pitch, s32 volume, s32 pan); /* change */
void func_80067328(s32 id, s32 echo);
void func_800673A0(s32 id);                                             /* stop */

#define racer (&racers[now_channel])

static void select(s32 surface) {
    sound = (s16)(surface_sound[surface] + now_channel - 1);
}

static void play(f32 pitch, s32 volume) {
    if (racer->tire_sound == sound) {
        func_800671F8(sound, PITCH_ONLY, pitch, -1, 255);
        /* In a tunnel the original turns the echo on and off in turn. */
        if (racer->in_tunnel != 0 && racer->tire_echo == 0) {
            func_80067328(sound, TUNNEL_ECHO);
            racer->tire_echo = 1;
        } else {
            func_80067328(sound, 0);
            racer->tire_echo = 0;
        }
        return;
    }
    if (racer->tire_sound_delay != 0) return;
    func_800673A0(racer->tire_sound);
    if (racer->in_tunnel != 0) {
        func_80066F84(sound, rate, volume, CENTER_PAN, TUNNEL_ECHO);
        racer->tire_echo = 1;
    } else {
        func_80066F84(sound, rate, volume, CENTER_PAN, 0);
        racer->tire_echo = 0;
    }
    racer->tire_sound = sound;
    racer->tire_sound_delay = CHANGE_DELAY;
}

static void play_spin(void) {
    if (first_surface == second_surface) {
        select(first_surface);
        spin = (f32)((f64)(racer->spin_amount[1] + racer->spin_amount[0]) * 0.5);
    } else if (first_surface == NONE || (second_surface != NONE && second_surface < first_surface)) {
        select(second_surface);
        spin = racer->spin_amount[1];
    } else {
        select(first_surface);
        spin = racer->spin_amount[0];
    }
    rate = (f32)(SPIN_RATE / (f64)spin);
    if ((f64)rate > SPIN_LIMIT) rate = SPIN_CAPPED;
    play((f32)(SPIN_PITCH - (f64)rate), SPIN_VOLUME);
}

static void play_slide(s32 vehicle) {
    D_800986F8 = NONE;
    counter = 0;
    do {
        scratch = racer->slide_surface[counter];
        if (scratch != NONE && (D_800986F8 < 0 || scratch < D_800986F8)) D_800986F8 = scratch;
        ++counter;
    } while (counter < WHEELS);
    if (D_800986F8 != NONE) {
        select(D_800986F8);
        rate = (f32)((f64)vehicles[vehicle].speed * SLIDE_PITCH + 0.5);
        play(rate, SLIDE_VOLUME);
    } else if (racer->tire_sound_delay == 0 && racer->tire_sound != NONE) {
        func_800673A0(racer->tire_sound);
        racer->tire_sound = NONE;
    }
}

__attribute__((section(".recomp_patch")))
void func_80025834(s32 vehicle) {
    if (racer->tire_sound_delay != 0) --racer->tire_sound_delay;
    /* The original reads the second surface only when the first is unset, so
     * play_spin can compare the first with an old value. */
    first_surface = racer->spin_surface[0];
    if (first_surface < 0) {
        second_surface = racer->spin_surface[1];
        if (second_surface < 0) {
            play_slide((s16)vehicle);
            return;
        }
    }
    play_spin();
}

/* Clears each player's surfaces, then lets that car's sound fade or stop. */
__attribute__((section(".recomp_patch")))
void func_800256C0(void) {
    for (now_channel = 1; now_channel <= player_count; ++now_channel) {
        racer->spin_surface[1] = NONE;
        racer->spin_surface[0] = NONE;
        racer->slide_surface[3] = NONE;
        racer->slide_surface[2] = NONE;
        racer->slide_surface[1] = NONE;
        racer->slide_surface[0] = NONE;
        func_80025834(vehicle_of_channel[now_channel]);
    }
}
