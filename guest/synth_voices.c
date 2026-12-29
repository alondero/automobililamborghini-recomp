#include "race_world.h"

/* Recovered USA audio synthesizer, sample stages: runtime 0x8007FD80..0x8007FF9C,
 * 0x800805C0..0x80081554, 0x800821C0..0x80082390 and 0x80085D90..0x80085E2C.
 * A voice is a chain of stages. Each one asks the stage before it for samples
 * and appends the audio microcode commands that work on them. Here are the
 * stage that reads samples, the one that changes their pitch, and the mixers
 * and the output at the end. Evidence: docs/audio-code-source.md. */

#define SYNTH __attribute__((noinline, section(".recomp_patch")))

typedef struct { u32 first, second; } Command;
static Command *put(Command *commands, u32 first, u32 second) {
    commands->first = first;
    commands->second = second;
    return commands + 1;
}
/* Operations of the audio microcode, in the top byte of a command. */
enum {
    DECODE = 0x01, CLEAR = 0x02, LOAD = 0x04, RESAMPLE = 0x05, SAVE = 0x06, SET_BUFFERS = 0x08,
    MOVE = 0x0a, LOAD_BOOK = 0x0b, MIX = 0x0c, INTERLEAVE = 0x0d, SET_LOOP = 0x0f,
};
#define OPERATION(code) ((u32)(code) << 24)
#define LOW_24(value) ((u32)(value) & 0xffffff)
#define LOW_16(value) ((u32)(value) & 0xffff)
#define PAIR(high, low) ((u32)(high) << 16 | LOW_16(low))
/* The microcode takes physical addresses. */
#define PHYSICAL(address) ((u32)(address) & 0x1fffffff)
/* The microcode moves blocks of eight bytes. */
#define BLOCKS_OF_8(size) LOW_16((size) - ((size) & 7) + 8)

/* Buffers in the microcode's own memory, as byte offsets. */
#define RESAMPLER_INPUT 0x140
#define MAIN_LEFT 0x440
#define MAIN_RIGHT 0x580
#define ECHO_LEFT 0x6c0
#define ECHO_RIGHT 0x800

/* The start of every stage. `run` appends commands for `samples` samples and
 * returns the end of the list. It may move `*buffer` to where they begin. */
typedef struct Stage Stage;
typedef Command *Run(Stage *stage, s16 *buffer, s32 samples, s32 time, Command *commands);
typedef s32 Set(Stage *stage, s32 parameter, u32 value);
struct Stage {
    Stage *source;
    Run *run;
    Set *set;
    s16 unknown_0c, unknown_0e;     /* only ever cleared */
    s32 kind;
};
_Static_assert(sizeof(Stage) == 0x14, "Stage size");
enum { KIND_READER = 0, KIND_RESAMPLER = 1, KIND_OUTPUT = 3, KIND_VOICE_MIXER = 6, KIND_ECHO_MIXER = 7 };

enum {
    SET_SOURCE = 1, ADD_SOURCE = 2, SET_RESET = 4, SET_WAVE = 5, SET_OUTPUT = 6, SET_PITCH = 7,
    SET_FIXED_PITCH = 8, SET_START = 9,
};

/* The game finds a stage's functions by their ROM address. */
#define RUN_ECHO_MIXER ((Run *)0x800805f0u)
#define RUN_PLAIN_READER ((Run *)0x800808e4u)
#define RUN_READER ((Run *)0x80080dbcu)
#define RUN_RESAMPLER ((Run *)0x8008134cu)
#define RUN_VOICE_MIXER ((Run *)0x800821f0u)
#define RUN_OUTPUT ((Run *)0x80082304u)
#define SET_ECHO_MIXER ((Set *)0x800805c0u)
#define SET_READER ((Set *)0x80080710u)
#define SET_RESAMPLER ((Set *)0x80081260u)
#define SET_VOICE_MIXER ((Set *)0x800821c0u)
#define SET_OUTPUT_STAGE ((Set *)0x800822d0u)

void *pool_allocate(s32 unused_0, s32 unused_1, void *pool, s32 count, s32 item_size);  /* memory from a pool */
u32 physical_address_of(void *address);                                                       /* physical address */

/* Copies bytes. */
SYNTH void copy_bytes(const u8 *source, u8 *target, s32 size) {
    for (s32 i = 0; i < size; ++i) target[i] = source[i];
}

SYNTH void set_up_stage(Stage *stage, Run *run, Set *set, s32 kind) {
    stage->source = 0;
    stage->run = run;
    stage->set = set;
    stage->unknown_0c = 0;
    stage->unknown_0e = 0;
    stage->kind = kind;
}

/* Reader: the first stage. It fetches a sound's samples and unpacks them. */

#define FRAME_SAMPLES 16            /* a packed frame: 9 bytes for 16 samples */
#define FRAME_BYTES 9
#define UNPACKED_FRAME (FRAME_SAMPLES * 2)
#define STATE_BYTES 32
#define FOREVER (-1)

typedef struct {
    u32 start, end;                 /* samples */
    s32 repeats;                    /* FOREVER, or a number that counts down */
    u8 state[STATE_BYTES];          /* packed sounds: the decoder's state at `start` */
} Loop;
typedef struct {
    s32 order, predictors;
    u8 coefficients[8];
} Book;
typedef struct {
    u32 samples;
    s32 size;                       /* bytes */
    u8 kind, unknown_09[3];
    Loop *loop;
    Book *book;
} Wave;
enum { WAVE_PACKED = 0, WAVE_PLAIN = 1 };

typedef u32 Fetch(u32 address, s32 size, void *context);
typedef Fetch *NewFetch(void **context);
typedef struct {
    Stage stage;
    void *state;                    /* 0x14 */
    u8 *loop_state;                 /* 0x18 */
    u32 loop_start, loop_end;       /* 0x1c */
    s32 repeats;                    /* 0x24 */
    Wave *wave;                     /* 0x28 */
    u32 book_size;                  /* 0x2c */
    Fetch *fetch;                   /* 0x30: brings samples from ROM, returns their address */
    void *context;                  /* 0x34 */
    u32 position;                   /* 0x38: sample */
    s32 frame_used;                 /* 0x3c: samples of the last frame already played */
    s32 fresh;                      /* 0x40: 1 clears the decoder's state */
    u32 address;                    /* 0x44: of the next sample */
} Reader;
_Static_assert(sizeof(Reader) == 0x48, "Reader size");
#define USE_LOOP_STATE 2

SYNTH void set_up_sample_reader(Reader *reader, NewFetch *new_fetch, void *pool) {
    set_up_stage(&reader->stage, RUN_READER, SET_READER, KIND_READER);
    reader->state = pool_allocate(0, 0, pool, 1, STATE_BYTES);
    reader->loop_state = pool_allocate(0, 0, pool, 1, STATE_BYTES);
    reader->fetch = new_fetch(&reader->context);
    reader->frame_used = 0;
    reader->fresh = 1;
    reader->address = 0;
}

static void take_loop(Reader *reader, const Loop *loop) {
    reader->loop_start = loop ? loop->start : 0;
    reader->loop_end = loop ? loop->end : 0;
    reader->repeats = loop ? loop->repeats : 0;
}

/* The caller ignores the result, and the original leaves none. */
SYNTH void change_sample_reader_setting(Reader *reader, s32 parameter, Wave *wave) {
    if (parameter == SET_WAVE) {
        reader->wave = wave;
        reader->position = 0;
        reader->address = wave->samples;
        if (wave->kind == WAVE_PACKED) {
            reader->stage.run = RUN_READER;
            wave->size = wave->size / FRAME_BYTES * FRAME_BYTES;
            reader->book_size = (u32)(wave->book->order * 16 * wave->book->predictors);
            take_loop(reader, wave->loop);
            if (wave->loop) copy_bytes(wave->loop->state, reader->loop_state, STATE_BYTES);
        } else if (wave->kind == WAVE_PLAIN) {
            reader->stage.run = RUN_PLAIN_READER;
            take_loop(reader, wave->loop);
        }
    } else if (parameter == SET_RESET) {
        reader->frame_used = 0;
        reader->fresh = 1;
        reader->position = 0;
        wave = reader->wave;
        if (!wave) return;
        reader->address = wave->samples;
        if ((wave->kind == WAVE_PACKED || wave->kind == WAVE_PLAIN) && wave->loop)
            reader->repeats = wave->loop->repeats;
    }
}

/* Loads `size` bytes of the sound into the microcode's memory. Loads begin at
 * a multiple of 8, so `*skew` says how many bytes come before the first one. */
static Command *load_sound(Reader *reader, Command *commands, s32 size, s32 buffer, s32 *skew) {
    const u32 found = reader->fetch(reader->address, size, reader->context);
    *skew = found & 7;
    commands = put(commands, OPERATION(SET_BUFFERS) | LOW_16(buffer), BLOCKS_OF_8(size + *skew));
    return put(commands, OPERATION(LOAD), found - (u32)*skew);
}

static void count_repeat(Reader *reader) {
    if (reader->repeats != FOREVER && reader->repeats != 0) --reader->repeats;
}
static u32 smaller(u32 a, u32 b) { return a < b ? a : b; }
static s32 at_least_zero(s32 value) { return value < 0 ? 0 : value; }

/* Whether the next samples cross the end of a loop that still repeats. */
static s32 reaches_loop_end(const Reader *reader, s32 samples) {
    return reader->position + (u32)samples > reader->loop_end && reader->repeats != 0;
}

/* Unpacked 16-bit sounds. */
SYNTH Command *run_plain_sample_reader(Reader *reader, s16 *buffer, s32 samples, s32 time, Command *commands) {
    s32 skew = 0;
    (void)time;
    if (samples == 0) return commands;
    if (reaches_loop_end(reader, samples)) {
        s32 part = (s32)(reader->loop_end - reader->position);
        if (part > 0) commands = load_sound(reader, commands, part * 2, *buffer, &skew);
        *buffer = (s16)(*buffer + skew);
        reader->position = reader->loop_start;
        reader->address = reader->wave->samples + reader->loop_start * 2;
        s32 target = *buffer;
        while (part < samples) {
            target += part * 2;
            samples -= part;
            count_repeat(reader);
            part = (s32)smaller((u32)samples, reader->loop_end - reader->loop_start);
            /* A load must also end up at a multiple of 8, and is then moved back. */
            const s32 gap = -target & 7;
            commands = load_sound(reader, commands, part * 2, target + gap, &skew);
            if (skew || gap)
                commands = put(commands, OPERATION(MOVE) | LOW_24(target + skew + gap), PAIR(target, part * 2));
        }
        reader->position += (u32)samples;
        reader->address += (u32)samples * 2;
        return commands;
    }
    const s32 size = samples * 2;
    s32 missing = at_least_zero((s32)(reader->address + (u32)size - reader->wave->samples - (u32)reader->wave->size));
    if (missing > size) missing = size;
    if (missing < size) {
        commands = load_sound(reader, commands, size - missing, *buffer, &skew);
        *buffer = (s16)(*buffer + skew);
        reader->position += (u32)samples;
    }
    reader->address += (u32)size;
    if (missing)
        commands = put(commands, OPERATION(CLEAR) | LOW_24(*buffer + size - missing), (u32)missing);
    return commands;
}

/* Loads `size` bytes of packed frames at `input` and unpacks them to `output`. */
static __attribute__((noinline)) Command *decode_frames(Reader *reader, Command *commands, s32 samples, s32 size,
                                                        s32 input, s32 output, s32 flags) {
    s32 skew = 0;
    input = (s16)input;
    output = (s16)output;
    if (size > 0) commands = load_sound(reader, commands, size, input, &skew);
    if (flags & USE_LOOP_STATE) commands = put(commands, OPERATION(SET_LOOP), PHYSICAL(reader->loop_state));
    commands = put(commands, OPERATION(SET_BUFFERS) | LOW_16(input + skew), PAIR(output, samples * 2));
    commands = put(commands, OPERATION(DECODE) | (flags & 0xff) << 16, PHYSICAL(reader->state));
    reader->fresh = 0;
    return commands;
}

/* The original gives this function its arguments in the saved registers s0 to
 * s6, which C cannot say. This entry moves them to where the function above
 * takes them. Only the packed reader below calls it, and that calls it directly. */
SYNTH __attribute__((naked)) void decode_sample_frames_entry(void) {
    __asm__(".set noreorder\n"
            "addiu $sp, $sp, -40\n"
            "sw $ra, 36($sp)\n"
            "move $a0, $s2\n"           /* reader */
            "move $a1, $s0\n"           /* commands */
            "move $a2, $s6\n"           /* samples */
            "move $a3, $s1\n"           /* size */
            "sw $s3, 16($sp)\n"         /* input */
            "sw $s5, 20($sp)\n"         /* output */
            "sw $s4, 24($sp)\n"         /* flags */
            "jal %0\n"
            " nop\n"
            "lw $ra, 36($sp)\n"
            "addiu $sp, $sp, 40\n"
            "jr $ra\n"
            " nop\n"
            ".set reorder" : : "i"(decode_frames));
}

static s32 frames_for(s32 samples) { return (samples + FRAME_SAMPLES - 1) >> 4; }

/* The samples wanted begin inside the first unpacked frame, or after the frame
 * the microcode puts there from its state. */
static void skip_used(const Reader *reader, s16 *buffer) {
    *buffer = (s16)(*buffer + (reader->frame_used ? reader->frame_used * 2 : UNPACKED_FRAME));
}

static void advance(Reader *reader, s32 samples, s32 size) {
    reader->frame_used = (reader->frame_used + samples) & (FRAME_SAMPLES - 1);
    reader->position += (u32)samples;
    reader->address += (u32)size;
}

/* Packed sounds. */
SYNTH Command *run_packed_sample_reader(Reader *reader, s16 *buffer, s32 samples, s32 time, Command *commands) {
    (void)time;
    if (samples == 0) return commands;
    commands = put(commands, OPERATION(LOAD_BOOK) | LOW_24(reader->book_size),
                   PHYSICAL(reader->wave->book->coefficients));
    const s32 looped = reaches_loop_end(reader, samples);
    s32 part = looped ? (s32)(reader->loop_end - reader->position) : samples;
    const s32 left_over = reader->frame_used ? FRAME_SAMPLES - reader->frame_used : 0;
    s32 wanted = at_least_zero(part - left_over);
    s32 frames = frames_for(wanted);
    s32 size = frames * FRAME_BYTES;

    if (looped) {
        commands = decode_frames(reader, commands, wanted, size, 0, *buffer, reader->fresh);
        skip_used(reader, buffer);
        reader->frame_used = reader->loop_start & (FRAME_SAMPLES - 1);
        reader->address = reader->wave->samples + (reader->loop_start / FRAME_SAMPLES + 1) * FRAME_BYTES;
        reader->position = reader->loop_start;
        s32 target = *buffer;
        while (part < samples) {
            /* Unpack behind what is there, then move the samples up to it. */
            const s32 unpacked = (target + (frames + 1) * UNPACKED_FRAME) & -UNPACKED_FRAME;
            samples -= part;
            target += part * 2;
            count_repeat(reader);
            part = (s32)smaller((u32)samples, reader->loop_end - reader->loop_start);
            wanted = at_least_zero(part + reader->frame_used - FRAME_SAMPLES);
            frames = frames_for(wanted);
            size = frames * FRAME_BYTES;
            commands = decode_frames(reader, commands, wanted, size, 0, unpacked, reader->fresh | USE_LOOP_STATE);
            commands = put(commands, OPERATION(MOVE) | LOW_24(reader->frame_used * 2 + unpacked), PAIR(target, part * 2));
        }
        advance(reader, samples, size);
        return commands;
    }

    /* Past the end of the sound there is silence. */
    const s32 available = frames * FRAME_SAMPLES + left_over;
    const s32 missing = at_least_zero((s32)(reader->address + (u32)size - reader->wave->samples - (u32)reader->wave->size));
    s32 silent = missing / FRAME_BYTES * FRAME_SAMPLES;
    s32 silence_start = 0;
    if (silent > available) silent = available;
    if (silent - (silent & (FRAME_SAMPLES - 1)) < samples) {
        commands = decode_frames(reader, commands, frames * FRAME_SAMPLES - silent, size - missing, 0, *buffer,
                                 reader->fresh);
        skip_used(reader, buffer);
        advance(reader, samples, size);
        silence_start = (available - silent) * 2;
    } else {
        reader->frame_used = 0;
        reader->address += (u32)size;
    }
    if (silent) {
        reader->frame_used = 0;
        commands = put(commands, OPERATION(CLEAR) | LOW_24(*buffer + silence_start), (u32)silent * 2);
    }
    return commands;
}

/* Resampler: plays the reader's samples faster or slower. */

typedef struct {
    Stage stage;
    void *state;                    /* 0x14 */
    f32 pitch;                      /* 0x18: input samples per output sample */
    s32 fixed_pitch;                /* 0x1c: pass samples on unchanged */
    f32 fraction;                   /* 0x20: input position between two samples */
    s32 fresh;                      /* 0x24 */
    s32 unknown_28, unknown_2c;     /* only ever cleared */
    s32 started;                    /* 0x30 */
} Resampler;
_Static_assert(sizeof(Resampler) == 0x34, "Resampler size");
#define PITCH_LIMIT F64_AT(0x8008f168u)     /* 1.99996 */
#define PITCH_MAX F32_AT(0x8008f170u)       /* 1.99996 */
#define PITCH_ONE 32768.0f

SYNTH void set_up_resampler(Resampler *resampler, void *pool) {
    set_up_stage(&resampler->stage, RUN_RESAMPLER, SET_RESAMPLER, KIND_RESAMPLER);
    resampler->state = pool_allocate(0, 0, pool, 1, STATE_BYTES);
    resampler->fresh = 1;
    resampler->started = 0;
    resampler->fixed_pitch = 0;
    resampler->unknown_28 = 0;
    resampler->unknown_2c = 0;
    resampler->fraction = 0.0f;
    resampler->pitch = 1.0f;
}

static void pass_on(const Stage *stage, s32 parameter, u32 value) {
    if (stage->source) stage->source->set(stage->source, parameter, value);
}

SYNTH s32 change_resampler_setting(Resampler *resampler, s32 parameter, u32 value) {
    const union { u32 bits; f32 pitch; } setting = { value };
    switch (parameter) {
    case SET_SOURCE:
        resampler->stage.source = (Stage *)value;
        break;
    case SET_RESET:
        resampler->fresh = 1;
        resampler->started = 0;
        resampler->fixed_pitch = 0;
        resampler->fraction = 0.0f;
        pass_on(&resampler->stage, SET_RESET, 0);
        break;
    case SET_START:
        resampler->started = 1;
        pass_on(&resampler->stage, SET_START, 0);
        break;
    case SET_PITCH:
        resampler->pitch = setting.pitch;
        break;
    case SET_FIXED_PITCH:
        resampler->fixed_pitch = 1;
        break;
    default:
        pass_on(&resampler->stage, parameter, value);
        break;
    }
    return 0;
}

SYNTH Command *run_resampler(Resampler *resampler, s16 *buffer, s32 samples, s32 time, Command *commands) {
    Stage *source = resampler->stage.source;
    s16 input = RESAMPLER_INPUT;
    if (samples == 0) return commands;
    if (resampler->fixed_pitch) {
        commands = source->run(source, &input, samples, time, commands);
        return put(commands, OPERATION(MOVE) | LOW_24(input), PAIR(*buffer, samples * 2));
    }
    if (resampler->pitch > PITCH_LIMIT) resampler->pitch = PITCH_MAX;
    /* The microcode knows 15 bits after the point, so count with no more. */
    resampler->pitch = (f32)(s32)(resampler->pitch * PITCH_ONE) / PITCH_ONE;
    const f32 position = resampler->fraction + resampler->pitch * (f32)samples;
    const s32 needed = (s32)position;
    resampler->fraction = position - (f32)needed;
    commands = source->run(source, &input, needed, time, commands);
    commands = put(commands, OPERATION(SET_BUFFERS) | LOW_16(input), PAIR(*buffer, samples * 2));
    const u32 step = LOW_16((s32)(resampler->pitch * PITCH_ONE));
    commands = put(commands, OPERATION(RESAMPLE) | (resampler->fresh & 0xff) << 16 | step,
                   physical_address_of(resampler->state));
    resampler->fresh = 0;
    return commands;
}

/* Mixers: they run every source, which adds its samples to the buffers. */

typedef struct {
    Stage stage;
    s32 count;                      /* 0x14 */
    s32 limit;                      /* 0x18: never checked */
    Stage **sources;                /* 0x1c */
} Mixer;
_Static_assert(sizeof(Mixer) == 0x20, "Mixer size");

static void new_mixer(Mixer *mixer, Run *run, Set *set, s32 kind, Stage **sources, s32 limit) {
    set_up_stage(&mixer->stage, run, set, kind);
    mixer->count = 0;
    mixer->limit = limit;
    mixer->sources = sources;
}
SYNTH void set_up_echo_mixer(Mixer *mixer, Stage **sources, s32 limit) {
    new_mixer(mixer, RUN_ECHO_MIXER, SET_ECHO_MIXER, KIND_ECHO_MIXER, sources, limit);
}
SYNTH void set_up_voice_mixer(Mixer *mixer, Stage **sources, s32 limit) {
    new_mixer(mixer, RUN_VOICE_MIXER, SET_VOICE_MIXER, KIND_VOICE_MIXER, sources, limit);
}

static s32 set_mixer(Mixer *mixer, s32 parameter, Stage *source) {
    if (parameter == ADD_SOURCE) mixer->sources[mixer->count++] = source;
    return 0;
}
SYNTH s32 change_echo_mixer_setting(Mixer *mixer, s32 parameter, Stage *source) { return set_mixer(mixer, parameter, source); }
SYNTH s32 change_voice_mixer_setting(Mixer *mixer, s32 parameter, Stage *source) { return set_mixer(mixer, parameter, source); }

/* The sources of this mixer are effects. Each returns its result in the echo
 * buffers, and that is added to the main ones. */
SYNTH Command *run_echo_mixer(Mixer *mixer, s16 *buffer, s32 samples, s32 time, Command *commands) {
    Stage **sources = mixer->sources;
    commands = put(commands, OPERATION(CLEAR) | MAIN_LEFT, (u32)samples * 2);
    commands = put(commands, OPERATION(CLEAR) | MAIN_RIGHT, (u32)samples * 2);
    for (s32 i = 0; i < mixer->count; ++i) {
        commands = sources[i]->run(sources[i], buffer, samples, time, commands);
        commands = put(commands, OPERATION(SET_BUFFERS), LOW_16(samples * 2));
        commands = put(commands, OPERATION(MIX) | 0x7fff, PAIR(ECHO_LEFT, MAIN_LEFT));
        commands = put(commands, OPERATION(MIX) | 0x7fff, PAIR(ECHO_RIGHT, MAIN_RIGHT));
    }
    return commands;
}

SYNTH Command *run_voice_mixer(Mixer *mixer, s16 *buffer, s32 samples, s32 time, Command *commands) {
    Stage **sources = mixer->sources;
    commands = put(commands, OPERATION(CLEAR) | ECHO_LEFT, (u32)samples * 2);
    commands = put(commands, OPERATION(CLEAR) | ECHO_RIGHT, (u32)samples * 2);
    for (s32 i = 0; i < mixer->count; ++i)
        commands = sources[i]->run(sources[i], buffer, samples, time, commands);
    return commands;
}

/* Output: joins left and right and stores them for the speakers. */

typedef struct {
    Stage stage;
    u32 target;                     /* 0x14: physical address */
    s32 unknown_18;                 /* only ever set to 1 */
} Output;
_Static_assert(sizeof(Output) == 0x1c, "Output size");

SYNTH void set_up_output(Output *output) {
    set_up_stage(&output->stage, RUN_OUTPUT, SET_OUTPUT_STAGE, KIND_OUTPUT);
    output->target = 0;
    output->unknown_18 = 1;
}

SYNTH s32 change_output_setting(Output *output, s32 parameter, u32 value) {
    if (parameter == SET_SOURCE) output->stage.source = (Stage *)value;
    else if (parameter == SET_OUTPUT) output->target = value;
    return 0;
}

SYNTH Command *run_output(Output *output, s16 *buffer, s32 samples, s32 time, Command *commands) {
    Stage *source = output->stage.source;
    commands = source->run(source, buffer, samples, time, commands);
    commands = put(commands, OPERATION(SET_BUFFERS), LOW_16(samples * 2));
    commands = put(commands, OPERATION(INTERLEAVE), PAIR(MAIN_LEFT, MAIN_RIGHT));
    commands = put(commands, OPERATION(SET_BUFFERS), LOW_16(samples * 4));
    return put(commands, OPERATION(SAVE), output->target);
}
