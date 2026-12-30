#include "race_world.h"

/* Recovered USA audio synthesizer, envelope stage: runtime 0x8007FF9C and
 * 0x80081560..0x800821B4. It is the last stage of a voice. It applies the
 * changes the players asked for at their exact sample, moves the volume of
 * both sides evenly to its target, and mixes the voice into the main and echo
 * buffers. Evidence: docs/audio-code-source.md. */

#define SYNTH __attribute__((noinline, section(".recomp_patch")))

typedef struct { u32 first, second; } Command;
static Command *put(Command *commands, u32 first, u32 second) {
    commands->first = first;
    commands->second = second;
    return commands + 1;
}
#define LOW_16(value) ((u32)(value) & 0xffff)
#define PAIR(high, low) ((u32)(high) << 16 | LOW_16(low))
/* Commands of the audio microcode. */
#define MIX_VOICE 0x03080000u
#define MIX_VOICE_FRESH 0x03090000u         /* with new volumes instead of its state */
#define SET_BUFFERS 0x08000000u
#define SET_OTHER_BUFFERS 0x08080000u
#define SET_RIGHT_RAMP 0x09000000u          /* target, then rate as 16.16 */
#define SET_LEFT_RAMP 0x09020000u
#define SET_RIGHT_VOLUME 0x09040000u
#define SET_LEFT_VOLUME 0x09060000u
#define SET_ECHO 0x09080000u                /* main and echo share */

/* Buffers in the microcode's own memory, as byte offsets. */
#define MAIN_LEFT 0x440
#define MAIN_RIGHT 0x580
#define ECHO_LEFT 0x6c0
#define ECHO_RIGHT 0x800

/* The start of every stage; see synth_voices.c. */
typedef struct Stage Stage;
typedef Command *Run(Stage *stage, s16 *buffer, s32 samples, s32 time, Command *commands);
typedef s32 Set(Stage *stage, s32 parameter, u32 value);
struct Stage {
    Stage *source;
    Run *run;
    Set *set;
    s16 unknown_0c, unknown_0e;
    s32 kind;
};
#define KIND_ENVELOPE 4
#define RUN_ENVELOPE ((Run *)0x80081c6cu)
#define SET_ENVELOPE ((Set *)0x80081674u)

/* Settings of a stage. An update with one of these types is such a setting. */
enum {
    SET_SOURCE = 1, ADD_UPDATE = 3, SET_RESET = 4, SET_WAVE = 5, SET_PITCH = 7, SET_FIXED_PITCH = 8, SET_START = 9,
};
/* Updates the envelope handles itself. */
enum {
    UPDATE_RELEASE = 0, UPDATE_VOLUME = 11, UPDATE_PAN = 12, UPDATE_START = 13, UPDATE_WAVE = 14, UPDATE_STOP = 15,
    UPDATE_ECHO = 16,
};

/* A change of a voice at a given sample. */
typedef struct Update {
    struct Update *next;
    s32 time;
    s16 kind;
    s16 fixed_pitch;
    u32 value;                      /* 0x0c: pitch, volume, pan, echo, wave or channel */
    union {
        s32 ramp;                   /* 0x10: samples a volume change takes */
        struct { s16 volume; u8 pan, echo; } start;
    } more;
    s32 start_ramp;                 /* 0x14 */
    u32 wave;                       /* 0x18 */
} Update;
_Static_assert(sizeof(Update) == 28, "Update size");

typedef struct {
    Stage stage;
    void *state;                    /* 0x14 */
    s16 pan;                        /* 0x18: 0 left, 127 right */
    s16 volume;                     /* 0x1a: volume asked for, squared */
    s16 left, right;                /* 0x1c: volumes now; at least 1 */
    s16 main_share, echo_share;     /* 0x20 */
    u16 left_rate_low;              /* 0x24: factor for every 8 samples, 16.16 */
    s16 left_rate, left_target;
    u16 right_rate_low;             /* 0x2a */
    s16 right_rate, right_target;
    s32 ramp_done, ramp;            /* 0x30: samples of the volume change */
    s32 changed;                    /* 0x38: volumes must be sent again */
    Update *updates, *last_update;  /* 0x3c */
    u32 unknown_44;                 /* only ever cleared */
    s32 started;                    /* 0x48 */
} Envelope;
_Static_assert(sizeof(Envelope) == 0x4c, "Envelope size");
_Static_assert(__builtin_offsetof(Envelope, right_target) == 0x2e, "Envelope ramps");
_Static_assert(__builtin_offsetof(Envelope, updates) == 0x3c, "Envelope updates");
#define STATE_BYTES 80

void *pool_allocate(s32 unused_0, s32 unused_1, void *pool, s32 count, s32 item_size);  /* memory from a pool */
u32 physical_address_of(void *address);                                                       /* physical address */
void set_up_stage(Stage *stage, Run *run, Set *set, s32 kind);                         /* new stage */
void retire_voice(u32 mixer, u32 channel);                                             /* frees a channel */
void return_update_record(Update *update);                                                     /* frees an update */
#define CHANNEL_DELAY 0xd8

/* A quarter of a cosine in 128 steps: the share of one side. The other side
 * takes the mirrored entry, so both together keep the same loudness. */
#define PAN_LAST 127
#define pan_share ((const s16 *)0x8008d3a0u)
static s16 near_share(s32 position) { return pan_share[position]; }
static s16 far_share(s32 position) { return pan_share[PAN_LAST - position]; }

static s16 times(s32 a, s32 b) { return (s16)((s32)((u32)a * (u32)b) >> 15); }

SYNTH void set_up_envelope(Envelope *envelope, void *pool) {
    set_up_stage(&envelope->stage, RUN_ENVELOPE, SET_ENVELOPE, KIND_ENVELOPE);
    envelope->state = pool_allocate(0, 0, pool, 1, STATE_BYTES);
    envelope->changed = 1;
    envelope->started = 0;
    envelope->volume = 1;
    envelope->left_target = 1;
    envelope->right_target = 1;
    envelope->left = 1;
    envelope->right = 1;
    envelope->main_share = 0;
    envelope->echo_share = 0;
    envelope->left_rate = 1;
    envelope->left_rate_low = 0;
    envelope->ramp_done = 0;
    envelope->ramp = 0;
    envelope->pan = 0;
    envelope->updates = 0;
    envelope->last_update = 0;
    envelope->unknown_44 = 0;
}

static void pass_on(const Envelope *envelope, s32 parameter, u32 value) {
    Stage *source = envelope->stage.source;
    if (source) source->set(source, parameter, value);
}

SYNTH s32 change_envelope_setting(Envelope *envelope, s32 parameter, u32 value) {
    switch (parameter) {
    case SET_SOURCE:
        envelope->stage.source = (Stage *)value;
        return 0;
    case ADD_UPDATE:
        if (envelope->last_update) envelope->last_update->next = (Update *)value;
        else envelope->updates = (Update *)value;
        envelope->last_update = (Update *)value;
        return 0;
    case SET_RESET:
        envelope->changed = 1;
        envelope->started = 0;
        envelope->volume = 1;
        break;
    case SET_START:
        envelope->started = 1;
        break;
    }
    pass_on(envelope, parameter, value);
    return 0;
}

/* A number times a power of two. */
SYNTH f64 scale_by_power_of_two(f64 number, s32 power) {
    return power ? number * (f64)(s32)(1u << (power & 31)) : number;
}

/* Splits a number into a part from 0.5 up to 1 and a power of two. */
SYNTH f64 split_fraction_exponent(f64 number, s32 *power) {
    *power = 0;
    if (number == 0.0) return number;
    f64 part = number > 0.0 ? number : -number;
    while (part >= 1.0) {
        part *= 0.5;
        ++*power;
    }
    while (part < 0.5) {
        part += part;
        --*power;
    }
    return number > 0.0 ? part : -part;
}

/* log2 of the middle of each sixteenth from 8/16 to 15/16. */
#define log2_of_sixteenth ((const f64 *)0x8008d4a0u)
#define NATURAL_LOG_OF_2 F64_AT(0x8008f180u)
#define FRACTION_MAX F64_AT(0x8008f188u)        /* 65535 */
#define TINY_STEPS 1073741824.0                 /* 2^30 */

/* The factor that takes the volume from `start` to `target` in `samples`
 * samples, applied once for every 8. The result is its whole part. */
static __attribute__((noinline)) s32 ramp_rate(f64 target, f64 start, s32 samples, u16 *low) {
    if (samples == 0) {
        *low = start <= target ? 0xffff : 0;
        return start <= target ? 0x7fff : 0;
    }
    if (target < 1.0) target = 1.0;
    if (start <= 0.0) start = 1.0;
    s32 steps = (s32)(1.0 / (f64)samples * TINY_STEPS);
    s32 power;
    const f64 part = split_fraction_exponent(target / start, &power);
    const f64 log2 = log2_of_sixteenth[(s32)(part * 16.0) - 8] + (f64)power;
    /* The root for one sample: many multiplications by a factor close to 1. */
    f64 factor = 1.0 + log2 * NATURAL_LOG_OF_2 / TINY_STEPS;
    f64 rate = 1.0;
    for (; steps != 0; steps >>= 1) {
        if (steps & 1) rate *= factor;
        factor *= factor;
    }
    rate *= rate;
    rate *= rate;
    rate *= rate;
    const s16 whole = (s16)(s32)rate;
    *low = (u16)(s32)((rate - (f64)(f32)whole) * FRACTION_MAX);
    return whole;
}

/* The volume `elapsed` samples after the start of a ramp. */
static __attribute__((noinline)) f32 volume_after(f32 start, s32 elapsed, s32 rate, u32 rate_low) {
    s32 steps = elapsed >> 3;
    if (steps == 0) return start;
    f32 factor = ((f32)(s32)((u32)rate << 16) + (f32)(s32)(rate_low & 0xffff)) / 65536.0f;
    f32 total = 1.0f;
    for (s32 bit = 0;;) {
        if (steps & 1) total *= factor;
        steps >>= 1;
        if (steps == 0) break;
        factor *= factor;
        if (++bit == 32) break;
    }
    return start * total;
}

static void set_targets(Envelope *envelope) {
    envelope->left_target = times(near_share(envelope->pan), envelope->volume);
    envelope->left_rate = (s16)ramp_rate(envelope->left_target, envelope->left, envelope->ramp, &envelope->left_rate_low);
    envelope->right_target = times(far_share(envelope->pan), envelope->volume);
    envelope->right_rate =
        (s16)ramp_rate(envelope->right_target, envelope->right, envelope->ramp, &envelope->right_rate_low);
}

/* Mixes `samples` samples of the voice, `*offset` bytes into the buffers. */
static __attribute__((noinline)) Command *mix_part(Envelope *envelope, s16 *input, const s16 *offset, s32 samples,
                                                   s32 time, Command *commands) {
    Stage *source = envelope->stage.source;
    if (envelope->started != 1 || samples == 0) return commands;
    commands = source->run(source, input, samples, time, commands);
    commands = put(commands, SET_BUFFERS | LOW_16(*input), PAIR(*offset + MAIN_LEFT, samples * 2));
    commands = put(commands, SET_OTHER_BUFFERS | LOW_16(*offset + MAIN_RIGHT),
                   PAIR(*offset + ECHO_LEFT, *offset + ECHO_RIGHT));
    u32 mix = MIX_VOICE;
    if (envelope->changed) {
        envelope->changed = 0;
        set_targets(envelope);
        commands = put(commands, SET_LEFT_VOLUME | LOW_16(envelope->left), 0);
        commands = put(commands, SET_RIGHT_VOLUME | LOW_16(envelope->right), 0);
        commands = put(commands, SET_LEFT_RAMP | LOW_16(envelope->left_target),
                       PAIR(envelope->left_rate, envelope->left_rate_low));
        commands = put(commands, SET_RIGHT_RAMP | LOW_16(envelope->right_target),
                       PAIR(envelope->right_rate, envelope->right_rate_low));
        commands = put(commands, SET_ECHO | LOW_16(envelope->main_share), LOW_16(envelope->echo_share));
        mix = MIX_VOICE_FRESH;
    }
    commands = put(commands, mix, physical_address_of(envelope->state));
    *input = (s16)(*input + samples * 2);
    envelope->ramp_done += samples;
    return commands;
}

/* Works out how far the volumes have come, so that a new ramp starts there. */
static void settle_volumes(Envelope *envelope) {
    if (envelope->ramp_done >= envelope->ramp) {
        envelope->left_target = times(near_share(envelope->pan), envelope->volume);
        envelope->ramp_done = envelope->ramp;
        envelope->left = envelope->left_target;
        envelope->right_target = times(far_share(envelope->pan), envelope->volume);
        envelope->right = envelope->right_target;
    } else {
        envelope->left = (s16)(s32)volume_after(envelope->left, envelope->ramp_done, envelope->left_rate,
                                                envelope->left_rate_low);
        envelope->right = (s16)(s32)volume_after(envelope->right, envelope->ramp_done, envelope->right_rate,
                                                 envelope->right_rate_low);
    }
    if (envelope->left == 0) envelope->left = 1;
    if (envelope->right == 0) envelope->right = 1;
}

static void set_echo(Envelope *envelope, s32 echo) {
    envelope->main_share = near_share(echo);
    envelope->echo_share = far_share(echo);
}

static void start_wave(Envelope *envelope, const Update *update, u32 wave) {
    if (update->fixed_pitch) envelope->stage.set(&envelope->stage, SET_FIXED_PITCH, 0);
    envelope->stage.set(&envelope->stage, SET_WAVE, wave);
    envelope->stage.set(&envelope->stage, SET_START, 0);
}

static void start_envelope(Envelope *envelope, const Update *update) {
    start_wave(envelope, update, update->wave);
    envelope->changed = 1;
    envelope->ramp_done = 0;
    envelope->ramp = update->start_ramp;
    envelope->volume = times(update->more.start.volume, update->more.start.volume);
    envelope->pan = update->more.start.pan;
    set_echo(envelope, update->more.start.echo);
    if (update->start_ramp) {
        envelope->left = 1;
        envelope->right = 1;
    } else {
        envelope->left = times(near_share(envelope->pan), envelope->volume);
        envelope->right = times(far_share(envelope->pan), envelope->volume);
    }
    pass_on(envelope, SET_PITCH, update->value);
}

static void change_volume(Envelope *envelope, const Update *update) {
    settle_volumes(envelope);
    if (update->kind == UPDATE_PAN) envelope->pan = (s16)update->value;
    if (update->kind == UPDATE_VOLUME) {
        envelope->ramp_done = 0;
        envelope->volume = times((s32)update->value, (s32)update->value);
        envelope->ramp = update->more.ramp;
    }
    if (update->kind == UPDATE_ECHO) set_echo(envelope, (s32)update->value);
    envelope->changed = 1;
}

/* Mixes up to each update that is due, applies it, then mixes the rest. */
SYNTH Command *run_envelope(Envelope *envelope, s16 *buffer, s32 samples, s32 time, Command *commands) {
    s16 input = 0, offset = 0;
    s32 mixed_to = time;
    (void)buffer;
    while (envelope->updates) {
        Update *update = envelope->updates;
        const s32 part = update->time - mixed_to;
        if (part > samples) break;
        mixed_to = update->time;
        switch (update->kind) {
        case UPDATE_START:
            start_envelope(envelope, update);
            break;
        case UPDATE_WAVE:
            start_wave(envelope, update, update->value);
            break;
        case UPDATE_VOLUME:
        case UPDATE_PAN:
        case UPDATE_ECHO:
            commands = mix_part(envelope, &input, &offset, part, time, commands);
            change_volume(envelope, update);
            break;
        case UPDATE_STOP:
            commands = mix_part(envelope, &input, &offset, part, time, commands);
            envelope->stage.set(&envelope->stage, SET_RESET, 0);
            break;
        case UPDATE_RELEASE:
            S32_AT(update->value + CHANNEL_DELAY) = 0;
            retire_voice(mixer_address, update->value);
            break;
        default:
            commands = mix_part(envelope, &input, &offset, part, time, commands);
            envelope->stage.set(&envelope->stage, update->kind, update->value);
            break;
        }
        offset = (s16)(offset + part * 2);
        samples -= part;
        envelope->updates = update->next;
        if (!envelope->updates) envelope->last_update = 0;
        return_update_record(update);
    }
    commands = mix_part(envelope, &input, &offset, samples, time, commands);
    if (envelope->ramp_done > envelope->ramp) envelope->ramp_done = envelope->ramp;
    return commands;
}

/* The original compiler gave three private functions of this stage their
 * arguments in registers of its own choice, which C cannot say. These entries
 * keep the original addresses usable: each moves the arguments to where the
 * function above takes them. The code above does not go through them. */
#define ENTRY __attribute__((naked, section(".recomp_patch")))

/* a0 samples, f14 target, f16 start, s1 low part of the rate */
ENTRY void volume_ramp_rate_entry(void) {
    __asm__(".set noreorder\n"
            "addiu $sp, $sp, -32\n"
            "sw $ra, 28($sp)\n"
            "mov.d $f12, $f14\n"
            "mov.d $f14, $f16\n"
            "sw $a0, 16($sp)\n"
            "sw $s1, 20($sp)\n"
            "jal %0\n"
            " nop\n"
            "lw $ra, 28($sp)\n"
            "addiu $sp, $sp, 32\n"
            "jr $ra\n"
            " nop\n"
            ".set reorder" : : "i"(ramp_rate));
}

/* s3 envelope, s6 input, s0 offset, s5 samples, a3 time, t0 commands */
ENTRY void mix_voice_part_entry(void) {
    __asm__(".set noreorder\n"
            "addiu $sp, $sp, -32\n"
            "sw $ra, 28($sp)\n"
            "sw $a3, 16($sp)\n"
            "sw $t0, 20($sp)\n"
            "move $a0, $s3\n"
            "move $a1, $s6\n"
            "move $a2, $s0\n"
            "move $a3, $s5\n"
            "jal %0\n"
            " nop\n"
            "lw $ra, 28($sp)\n"
            "addiu $sp, $sp, 32\n"
            "jr $ra\n"
            " nop\n"
            ".set reorder" : : "i"(mix_part));
}

/* f12 start, a0 elapsed, a1 rate, a2 low part of the rate */
ENTRY void ramp_volume_after_entry(void) {
    __asm__(".set noreorder\n"
            "addiu $sp, $sp, -32\n"
            "sw $ra, 28($sp)\n"
            "move $a3, $a2\n"
            "move $a2, $a1\n"
            "move $a1, $a0\n"
            "jal %0\n"
            " nop\n"
            "lw $ra, 28($sp)\n"
            "addiu $sp, $sp, 32\n"
            "jr $ra\n"
            " nop\n"
            ".set reorder" : : "i"(volume_after));
}
