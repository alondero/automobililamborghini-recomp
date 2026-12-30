#ifndef LAMBO_GUEST_MIXER_H
#define LAMBO_GUEST_MIXER_H

#include "guest_globals.h"

/* The synthesizer's one record: guest/audio_mixer.c runs it. Stage and Player
 * are described where they are used. Evidence: docs/audio-code-source.md. */
typedef struct Link {
    struct Link *next, *previous;
} Link;

/* A change of one voice, waiting for its sample. */
typedef struct Update {
    struct Update *next;
} Update;

typedef struct Mixer {
    struct Player *players;
    Link free_voices;           /* 0x04 */
    Link used_voices;           /* 0x0c */
    Link ended_voices;          /* 0x14: free again after this command list */
    s32 update_time;            /* 0x1c: the time given to new voice changes */
    s32 time;                   /* 0x20: start of the next block */
    u8 unknown_24[8];
    Update *free_updates;       /* 0x2c */
    u8 unknown_30[8];
    struct Stage *output;       /* 0x38 */
    u8 unknown_3c[8];
    s32 sample_rate;            /* 0x44 */
    s32 block_limit;            /* 0x48: most samples of one block */
} Mixer;
_Static_assert(__builtin_offsetof(Mixer, output) == 0x38, "Mixer output");
_Static_assert(__builtin_offsetof(Mixer, sample_rate) == 0x44, "Mixer sample rate");
_Static_assert(__builtin_offsetof(Mixer, block_limit) == 0x48, "Mixer block limit");
#define mixer (*(Mixer **)&mixer_address)

#endif
