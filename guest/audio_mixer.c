#include "race_world.h"

/* Recovered USA audio library, mixer: runtime 0x80078CE4..0x80078D50,
 * 0x80078E98..0x80079270, 0x8007FA90..0x8007FB2C and 0x8007FC80. It owns the
 * voices of the audio microcode, calls the effect and song players when they
 * are due and builds one audio command list. Time is counted in samples.
 * Evidence: docs/audio-code-source.md. */

typedef struct Link {
    struct Link *next, *previous;
} Link;

typedef struct Player Player;
/* The effect player and the song player begin with this record. `due_now` does
 * what is due and returns the microseconds until its next turn. */
struct Player {
    Player *next;
    u32 self;
    s32 (*due_now)(Player *player);
    s32 unknown_0c;
    s32 due;                    /* sample */
};

/* The last stage of the sound chain. The other stages hang below it. */
typedef struct Stage Stage;
struct Stage {
    u32 unknown_00;
    u32 (*pull)(Stage *stage, s16 *output, s32 samples, s32 time, u32 commands);
    s32 (*set)(Stage *stage, s32 parameter, u32 value);
};
#define SET_OUTPUT 6

/* A change of one voice, waiting for its sample. */
typedef struct Update {
    struct Update *next;
} Update;

typedef struct {
    Player *players;
    Link free_voices;           /* 0x04 */
    Link used_voices;           /* 0x0c */
    Link ended_voices;          /* 0x14: free again after this command list */
    s32 update_time;            /* 0x1c: the time given to new voice changes */
    s32 time;                   /* 0x20: start of the next block */
    u8 unknown_24[8];
    Update *free_updates;       /* 0x2c */
    u8 unknown_30[8];
    Stage *output;              /* 0x38 */
    u8 unknown_3c[8];
    s32 sample_rate;            /* 0x44 */
    s32 block_limit;            /* 0x48: most samples of one block */
} Mixer;
_Static_assert(__builtin_offsetof(Mixer, output) == 0x38, "Mixer output");
_Static_assert(__builtin_offsetof(Mixer, block_limit) == 0x48, "Mixer block limit");
#define mixer (*(Mixer **)0x8008d0f0u)

#define BLOCK 16                /* the microcode works in blocks of 16 samples */
#define NEVER 0x7fffffff
#define INTERRUPTS_OFF 1u
#define SEGMENT_COMMAND 0x07000000u     /* segment 0 starts at address 0 */

u32 osSetIntMask_recomp(u32 mask);
void unlink_list_item(Link *item);                     /* takes it out of its list */
void link_list_item_after(Link *item, Link *after);
void set_up_synthesizer(Mixer *memory, u32 settings);    /* builds the mixer */

__attribute__((noinline, section(".recomp_patch")))
void clear_mixer_players(Mixer *stopped) {
    stopped->players = 0;
}

__attribute__((noinline, section(".recomp_patch")))
void stop_audio_library(void) {
    if (mixer == 0) return;
    clear_mixer_players(mixer);
    mixer = 0;
}

__attribute__((noinline, section(".recomp_patch")))
void start_audio_library(Mixer *memory, u32 settings) {
    if (mixer != 0) return;
    mixer = memory;
    set_up_synthesizer(memory, settings);
}

static s32 samples_in(const Mixer *from, s32 microseconds) {
    const f32 samples = (f32)((f64)((f32)microseconds * (f32)from->sample_rate) / 1000000.0 + 0.5);
    return (s32)samples;
}

/* Samples in a time, down to a whole block. */
__attribute__((noinline, section(".recomp_patch")))
s32 microseconds_to_samples(const Mixer *from, s32 microseconds) {
    return samples_in(from, microseconds) & -BLOCK;
}

__attribute__((noinline, section(".recomp_patch")))
void retire_voice(Mixer *from, Link *voice) {
    unlink_list_item(voice);
    link_list_item_after(voice, &from->ended_voices);
}

__attribute__((noinline, section(".recomp_patch")))
void free_retired_voices(Mixer *from) {
    Link *voice;
    while ((voice = from->ended_voices.next) != 0) {
        unlink_list_item(voice);
        link_list_item_after(voice, &from->free_voices);
    }
}

__attribute__((noinline, section(".recomp_patch")))
void return_update_record(Update *update) {
    update->next = mixer->free_updates;
    mixer->free_updates = update;
}

/* A free update record, or 0. */
__attribute__((noinline, section(".recomp_patch")))
Update *take_update_record(void) {
    Update *const update = mixer->free_updates;
    if (update == 0) return 0;
    mixer->free_updates = update->next;
    update->next = 0;
    return update;
}

static Player *first_due(const Mixer *from) {
    Player *player, *first = 0;
    s32 wait = NEVER;
    for (player = from->players; player != 0; player = player->next) {
        if (player->due - from->time < wait) {
            first = player;
            wait = player->due - from->time;
        }
    }
    return first;
}

/* Builds the commands for `samples` samples at `output` and returns their end.
 * All players that are due in that time run first, so their voice changes are
 * known before the first block is made. */
__attribute__((noinline, section(".recomp_patch")))
u32 build_audio_commands(u32 commands, s32 *command_count, u32 output, s32 samples) {
    Mixer *const from = mixer;
    s16 unused_output = 0;
    u32 end = commands;
    Player *player;
    s32 wait;
    if (from->players == 0) {
        *command_count = 0;
        return commands;
    }
    player = first_due(from);
    from->update_time = player->due;
    while (player->due - from->time < samples) {
        from->update_time &= -BLOCK;
        wait = samples_in(from, player->due_now(player));
        player->due += wait;
        player = first_due(from);
        from->update_time = player->due;
    }
    from->update_time &= -BLOCK;
    while (samples > 0) {
        const s32 block = from->block_limit < samples ? from->block_limit : samples;
        Stage *const stage = from->output;
        ((u32 *)end)[0] = SEGMENT_COMMAND;
        ((u32 *)end)[1] = 0;
        stage->set(stage, SET_OUTPUT, output);
        end = stage->pull(stage, &unused_output, block, from->time, end + 8);
        from->time += block;
        samples -= block;
        output += (u32)block << 2;      /* two channels of 16 bits */
    }
    *command_count = (s32)(end - commands) >> 3;
    free_retired_voices(from);
    return end;
}

/* Takes a player off the mixer. */
__attribute__((noinline, section(".recomp_patch")))
void remove_player_from_mixer(Mixer *from, Player *player) {
    Player *at, *before = 0;
    u32 mask;
    if (from->players == 0) return;
    mask = osSetIntMask_recomp(INTERRUPTS_OFF);
    for (at = from->players; at != 0; before = at, at = at->next) {
        if (at != player) continue;
        if (before != 0) before->next = at->next;
        else from->players = at->next;
        player->next = 0;
        break;
    }
    osSetIntMask_recomp(mask);
}
