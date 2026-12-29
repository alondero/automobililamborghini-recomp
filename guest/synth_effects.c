#include "race_world.h"
#include "mixer.h"

/* Recovered USA audio synthesizer, echo effect: runtime 0x80080040..0x8008051C
 * and 0x80085E30..0x80086A7C. The echo keeps the past of the echo buffers in a
 * ring in RAM, the delay line. A list of taps reads it at one age, changes it
 * and writes it back at another. Evidence: docs/audio-code-source.md. */

#define SYNTH __attribute__((noinline, section(".recomp_patch")))

typedef struct { u32 first, second; } Command;
static Command *put(Command *commands, u32 first, u32 second) {
    commands->first = first;
    commands->second = second;
    return commands + 1;
}
/* Operations of the audio microcode, in the top byte of a command. */
enum {
    CLEAR = 0x02, LOAD = 0x04, RESAMPLE = 0x05, SAVE = 0x06, SET_BUFFERS = 0x08, MOVE = 0x0a, LOAD_BOOK = 0x0b,
    MIX = 0x0c, FILTER = 0x0e,
};
#define OPERATION(code) ((u32)(code) << 24)
#define LOW_16(value) ((u32)(value) & 0xffff)
#define PAIR(high, low) ((u32)(high) << 16 | LOW_16(low))

/* Buffers in the microcode's own memory, as byte offsets. */
#define WORK_A 0
#define WORK_B 0x140
#define CHORUS_INPUT 0x280
#define ECHO_LEFT 0x6c0             /* the voices' echo share; also the result */
#define ECHO_RIGHT 0x800            /* the taps add up here */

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
#define KIND_EFFECT 5
#define SET_SOURCE 1
#define RUN_EFFECT ((Run *)0x8008673cu)
#define SET_EFFECT ((Set *)0x80086724u)
#define CHANGE_EFFECT 0x800864c8u

#define STATE_BYTES 32
#define COEFFICIENTS 16
typedef struct {
    s16 cutoff;                     /* 0x00: halved when it is set up */
    s16 gain;                       /* 0x02 */
    u8 unknown_04[4];
    s16 coefficients[COEFFICIENTS]; /* 0x08 */
    void *state;                    /* 0x28 */
    s32 fresh;                      /* 0x2c */
} LowPass;
_Static_assert(sizeof(LowPass) == 0x30, "LowPass size");
#define FILTER_STATE_BYTES 8

/* Only the fields of a resampler stage that a chorus uses. */
typedef struct {
    u8 unknown_00[0x14];
    void *state;                    /* 0x14 */
    u8 unknown_18[8];
    f32 fraction;                   /* 0x20 */
    s32 fresh;                      /* 0x24 */
    u8 unknown_28[0x0c];
} ChorusResampler;
_Static_assert(sizeof(ChorusResampler) == 0x34, "ChorusResampler size");

typedef struct {
    s32 input, output;              /* ages in samples */
    s16 forward, back;              /* 0x08: input into output, output into input */
    s16 gain;                       /* 0x0c: share of the result */
    u8 unknown_0e[2];
    f32 chorus_step;                /* 0x10: for each sample */
    f32 chorus_phase;               /* 0x14: -2 to 2 */
    s32 chorus_offset;              /* 0x18: samples */
    f32 chorus_depth;               /* 0x1c: samples */
    LowPass *low_pass;              /* 0x20 */
    ChorusResampler *resampler;     /* 0x24: 0 without a chorus */
} Tap;
_Static_assert(sizeof(Tap) == 0x28, "Tap stride");

typedef struct {
    Stage stage;
    s16 *line;                      /* 0x14 */
    s16 *now;                       /* 0x18: where the next samples go */
    u32 length;                     /* 0x1c: samples */
    Tap *taps;                      /* 0x20 */
    u8 tap_count;                   /* 0x24 */
    u8 unknown_25[3];
    u32 change;                     /* 0x28 */
} Effect;
_Static_assert(sizeof(Effect) == 0x2c, "Effect size");

/* What the synthesizer is built from; the effect uses three fields. */
typedef struct {
    u8 unknown_00[0x18];
    s32 sample_rate;                /* 0x18 */
    u8 effect;                      /* 0x1c */
    u8 unknown_1d[3];
    const s32 *own_effect;          /* 0x20 */
} Settings;

/* An effect's description: the number of taps, the length, then the taps. */
typedef struct {
    s32 input, output, back, forward, gain;
    s32 chorus_rate, chorus_depth;
    s32 cutoff;
} TapSetup;
typedef struct {
    s32 tap_count, length;
    TapSetup taps[];
} EffectSetup;
/* Named after what the ROM's setups do. */
enum { SMALL_ROOM = 1, BIG_ROOM = 2, CHORUS = 3, FLANGE = 4, ECHO = 5, OWN = 6 };
#define SETUP_AT(address) ((const EffectSetup *)(address))

#define SMALL_ROOM_SETUP ((const EffectSetup *)0x8008d210u)
#define BIG_ROOM_SETUP ((const EffectSetup *)0x8008d278u)
#define ECHO_SETUP ((const EffectSetup *)0x8008d300u)
#define CHORUS_SETUP ((const EffectSetup *)0x8008d328u)
#define FLANGE_SETUP ((const EffectSetup *)0x8008d350u)
#define EMPTY_SETUP ((const EffectSetup *)0x8008d378u)       /* no taps */

void *pool_allocate(s32 unused_0, s32 unused_1, void *pool, s32 count, s32 item_size);  /* memory from a pool */
u32 physical_address_of(const void *address);                                                 /* physical address */
void set_up_stage(Stage *stage, Run *run, Set *set, s32 kind);                         /* new stage */

/* Fills in a low-pass filter from its cutoff. */
SYNTH void set_low_pass_filter(LowPass *filter) {
    const s16 cutoff = (s16)(filter->cutoff >> 1);
    filter->gain = (s16)(0x4000 - cutoff);
    filter->fresh = 1;
    for (s32 i = 0; i < 8; ++i) filter->coefficients[i] = 0;
    filter->coefficients[8] = cutoff;
    const f64 ratio = (f64)cutoff / 16384.0;
    f64 power = ratio;
    for (s32 i = 9; i < COEFFICIENTS; ++i) {
        power *= ratio;
        filter->coefficients[i] = (s16)(s32)(power * 16384.0);
    }
}

/* The chorus rate is in thousandths of half a cycle per second. The depth is in
 * hundredths of a cent, and a cent is a pitch step of 1/1200 octave. */
#define DEPTH_UNIT F64_AT(0x8008f138u)      /* cents: 100 * 1200 / ln 2 */
#define DEPTH_UNIT_COPY F64_AT(0x8008f200u)
static f32 chorus_step(s32 rate, s32 sample_rate) {
    const f64 cycles = (f32)rate / 1000.0f;
    return (f32)((cycles + cycles) / (f64)sample_rate);
}
static f32 chorus_depth(s32 depth, f64 unit, const Tap *tap) {
    return (f32)((f64)(f32)depth / unit * (f64)(u32)(tap->output - tap->input));
}

static const EffectSetup *effect_setup(const Settings *settings) {
    switch (settings->effect) {
    case SMALL_ROOM: return SMALL_ROOM_SETUP;
    case BIG_ROOM: return BIG_ROOM_SETUP;
    case ECHO: return ECHO_SETUP;
    case CHORUS: return CHORUS_SETUP;
    case FLANGE: return FLANGE_SETUP;
    case OWN: return (const EffectSetup *)settings->own_effect;
    default: return EMPTY_SETUP;
    }
}

static void new_tap(Tap *tap, const TapSetup *setup, s32 sample_rate, void *pool) {
    tap->input = setup->input;
    tap->output = setup->output;
    tap->back = (s16)setup->back;
    tap->forward = (s16)setup->forward;
    tap->gain = (s16)setup->gain;
    if (setup->chorus_rate) {
        tap->chorus_step = chorus_step(setup->chorus_rate, sample_rate);
        tap->chorus_phase = 1.0f;
        tap->chorus_offset = 0;
        tap->chorus_depth = chorus_depth(setup->chorus_depth, DEPTH_UNIT, tap);
        tap->resampler = pool_allocate(0, 0, pool, 1, sizeof(ChorusResampler));
        tap->resampler->state = pool_allocate(0, 0, pool, 1, STATE_BYTES);
        tap->resampler->fraction = 0.0f;
        tap->resampler->fresh = 1;
    } else {
        tap->resampler = 0;
    }
    if (setup->cutoff) {
        tap->low_pass = pool_allocate(0, 0, pool, 1, sizeof(LowPass));
        tap->low_pass->state = pool_allocate(0, 0, pool, 1, FILTER_STATE_BYTES);
        tap->low_pass->cutoff = (s16)setup->cutoff;
        set_low_pass_filter(tap->low_pass);
    } else {
        tap->low_pass = 0;
    }
}

SYNTH void set_up_effect(Effect *effect, const Settings *settings, void *pool) {
    set_up_stage(&effect->stage, 0, SET_EFFECT, KIND_EFFECT);
    effect->stage.run = RUN_EFFECT;
    effect->change = CHANGE_EFFECT;
    const EffectSetup *setup = effect_setup(settings);
    effect->tap_count = (u8)setup->tap_count;
    effect->length = (u32)setup->length;
    effect->taps = pool_allocate(0, 0, pool, setup->tap_count & 0xff, sizeof(Tap));
    effect->line = pool_allocate(0, 0, pool, (s32)effect->length, sizeof(s16));
    effect->now = effect->line;
    /* A line of 65536 samples or more never ends this loop. */
    for (u16 i = 0; i < effect->length; ++i) effect->line[i] = 0;
    for (u16 i = 0; i < effect->tap_count; ++i)
        new_tap(&effect->taps[i], &setup->taps[i], settings->sample_rate, pool);
}

SYNTH s32 set_effect_source(Effect *effect, s32 parameter, Stage *source) {
    if (parameter == SET_SOURCE) effect->stage.source = source;
    return 0;
}

/* Changes one number of a tap. Numbers count from 2, eight for each tap. */
SYNTH s32 change_effect_setting(Effect *effect, s32 number, const s32 *setting) {
    enum { INPUT, OUTPUT, BACK, FORWARD, GAIN, CHORUS_RATE, CHORUS_DEPTH, CUTOFF };
    const s32 value = *setting;
    number -= 2;
    Tap *tap = &effect->taps[number / 8];
    switch (number & 7) {
    case INPUT: tap->input = value & ~7; break;
    case OUTPUT: tap->output = value & ~7; break;
    case BACK: tap->back = (s16)value; break;
    case FORWARD: tap->forward = (s16)value; break;
    case GAIN: tap->gain = (s16)value; break;
    case CHORUS_RATE: tap->chorus_step = chorus_step(value, mixer->sample_rate); break;
    case CHORUS_DEPTH: tap->chorus_depth = chorus_depth(value, DEPTH_UNIT_COPY, tap); break;
    case CUTOFF:
        if (!tap->low_pass) break;
        tap->low_pass->cutoff = (s16)value;
        set_low_pass_filter(tap->low_pass);
        break;
    }
    return 0;
}

/* Moves the chorus on by `samples` and returns its distance from the middle.
 * The phase runs from -2 to 2, and its size makes a triangle wave. */
SYNTH f32 advance_chorus(Tap *tap, s32 samples) {
    tap->chorus_phase += tap->chorus_step * (f32)samples;
    const f64 phase = tap->chorus_phase;
    tap->chorus_phase = (f32)(phase > 2.0 ? phase - 4.0 : phase);
    f32 size = tap->chorus_phase;
    if (size < 0.0f) size = -size;
    return tap->chorus_depth * (f32)(size - 1.0);
}

SYNTH Command *run_low_pass_filter(LowPass *filter, s32 buffer, s32 samples, Command *commands) {
    commands = put(commands, OPERATION(SET_BUFFERS) | LOW_16(buffer), PAIR(buffer, samples * 2));
    commands = put(commands, OPERATION(LOAD_BOOK) | sizeof filter->coefficients, physical_address_of(filter->coefficients));
    commands = put(commands, OPERATION(FILTER) | (filter->fresh & 0xff) << 16 | LOW_16(filter->gain),
                   physical_address_of(filter->state));
    filter->fresh = 0;
    return commands;
}

static s16 *line_end(const Effect *effect) { return effect->line + effect->length; }
/* Ages reach back over the start of the ring. */
static s16 *in_line(const Effect *effect, s16 *place) { return place < effect->line ? place + effect->length : place; }

SYNTH Command *save_to_delay_line(Effect *effect, s16 *place, s32 buffer, s32 samples, Command *commands) {
    s16 *const end = line_end(effect);
    place = in_line(effect, place);
    if (end < place + samples) {
        const s32 before = (s32)(end - place), after = (s32)(place + samples - end);
        commands = put(commands, OPERATION(SET_BUFFERS), PAIR(buffer, before * 2));
        commands = put(commands, OPERATION(SAVE), physical_address_of(place));
        commands = put(commands, OPERATION(SET_BUFFERS), PAIR(buffer + before * 2, after * 2));
        commands = put(commands, OPERATION(SAVE), physical_address_of(effect->line));
        return put(commands, OPERATION(SET_BUFFERS), LOW_16(samples * 2));
    }
    commands = put(commands, OPERATION(SET_BUFFERS), PAIR(buffer, samples * 2));
    return put(commands, OPERATION(SAVE), physical_address_of(place));
}

SYNTH Command *load_from_delay_line(Effect *effect, s16 *place, s32 buffer, s32 samples, Command *commands) {
    s16 *const end = line_end(effect);
    place = in_line(effect, place);
    if (end < place + samples) {
        const s32 before = (s32)(end - place), after = (s32)(place + samples - end);
        commands = put(commands, OPERATION(SET_BUFFERS) | LOW_16(buffer), LOW_16(before * 2));
        commands = put(commands, OPERATION(LOAD), physical_address_of(place));
        commands = put(commands, OPERATION(SET_BUFFERS) | LOW_16(buffer + before * 2), LOW_16(after * 2));
        commands = put(commands, OPERATION(LOAD), physical_address_of(effect->line));
    } else {
        commands = put(commands, OPERATION(SET_BUFFERS) | LOW_16(buffer), LOW_16(samples * 2));
        commands = put(commands, OPERATION(LOAD), physical_address_of(place));
    }
    return put(commands, OPERATION(SET_BUFFERS), LOW_16(samples * 2));
}

/* Loads a tap's output. With a chorus it is read a little faster or slower, so
 * its age swings around the set one. */
SYNTH Command *load_delay_tap(Effect *effect, Tap *tap, s32 buffer, s32 samples, Command *commands) {
    ChorusResampler *resampler = tap->resampler;
    if (!resampler) return load_from_delay_line(effect, effect->now - tap->output, buffer, samples, commands);
    const s32 span = tap->output - tap->input;
    f32 swing = advance_chorus(tap, samples) / (f32)span;
    swing = (f32)(s32)(swing * 32768.0f) / 32768.0f;    /* the microcode's precision */
    const f32 pitch = (f32)(1.0 - swing);
    const f32 position = resampler->fraction + pitch * (f32)samples;
    const s32 needed = (s32)position;
    resampler->fraction = position - (f32)needed;
    s16 *const place = effect->now - (tap->output - tap->chorus_offset);
    /* Loads begin at a multiple of 8 bytes. */
    const s32 skew = (s32)((u32)place & 7) >> 1;
    commands = load_from_delay_line(effect, place - skew, CHORUS_INPUT, needed + skew, commands);
    commands = put(commands, OPERATION(SET_BUFFERS) | LOW_16(CHORUS_INPUT + skew * 2), PAIR(buffer, samples * 2));
    commands = put(commands, OPERATION(RESAMPLE) | (resampler->fresh & 0xff) << 16 | LOW_16((s32)(pitch * 32768.0f)),
                   physical_address_of(resampler->state));
    resampler->fresh = 0;
    tap->chorus_offset += needed - samples;
    return commands;
}

static Command *mix(Command *commands, s32 gain, s32 from, s32 into) {
    return put(commands, OPERATION(MIX) | LOW_16(gain), PAIR(from, into));
}

SYNTH Command *run_effect(Effect *effect, s16 *buffer, s32 samples, s32 time, Command *commands) {
    Stage *source = effect->stage.source;
    commands = source->run(source, buffer, samples, time, commands);

    /* Join both sides at 0.707 each and store them as the newest samples. */
    commands = put(commands, OPERATION(SET_BUFFERS), LOW_16(samples * 2));
    commands = mix(commands, 0xda83, ECHO_LEFT, ECHO_LEFT);
    commands = mix(commands, 0x5a82, ECHO_RIGHT, ECHO_LEFT);
    commands = save_to_delay_line(effect, effect->now, ECHO_LEFT, samples, commands);
    commands = put(commands, OPERATION(CLEAR) | ECHO_RIGHT, (u32)samples * 2);

    s32 input = WORK_A, output = WORK_B;
    s16 *last_output = 0;
    for (s16 i = 0; i < effect->tap_count; ++i) {
        Tap *tap = &effect->taps[i];
        s16 *const input_place = effect->now - tap->input;
        s16 *const output_place = effect->now - tap->output;
        if (input_place == last_output) {
            const s32 loaded = output;      /* still there from the tap before */
            output = input;
            input = loaded;
        } else {
            commands = load_from_delay_line(effect, input_place, input, samples, commands);
        }
        commands = load_delay_tap(effect, tap, output, samples, commands);
        if (tap->forward) {
            commands = mix(commands, tap->forward, input, output);
            if (!tap->resampler && !tap->low_pass)
                commands = save_to_delay_line(effect, output_place, output, samples, commands);
        }
        if (tap->back) {
            commands = mix(commands, tap->back, output, input);
            commands = save_to_delay_line(effect, input_place, input, samples, commands);
        }
        if (tap->low_pass) commands = run_low_pass_filter(tap->low_pass, output, samples, commands);
        if (!tap->resampler) commands = save_to_delay_line(effect, output_place, output, samples, commands);
        if (tap->gain) commands = mix(commands, tap->gain, output, ECHO_RIGHT);
        /* The original adds the age here and subtracts it above, so the two
         * places almost never match and the input is loaded again. */
        last_output = effect->now + tap->output;
    }
    effect->now += samples;
    if (effect->now > line_end(effect)) effect->now -= effect->length;
    return put(commands, OPERATION(MOVE) | ECHO_RIGHT, PAIR(ECHO_LEFT, samples * 2));
}
