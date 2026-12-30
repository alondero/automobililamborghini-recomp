#ifndef LAMBO_GUEST_SOUND_BANK_H
#define LAMBO_GUEST_SOUND_BANK_H

#include "types.h"

/* A bank file: the instruments for a song, or all sound effects as one
 * instrument. Its addresses are offsets until relocate_bank_file has run.
 * What a sound holds is in guest/song_data.c. */
typedef struct {
    u8 volume, pan, priority, located;
    u8 unknown_04[8];           /* tremolo and vibrato, guest/song_player.c */
    s16 bend_range;
    s16 sound_count;
    u32 sounds[1];
} Instrument;
_Static_assert(__builtin_offsetof(Instrument, sounds) == 0x10, "Instrument sounds");

typedef struct {
    s16 instrument_count;
    u8 located;
    s32 sample_rate;
    u32 percussion;
    u32 instruments[1];
} Bank;
_Static_assert(__builtin_offsetof(Bank, instruments) == 0x0c, "Bank instruments");

typedef struct {
    s16 magic, bank_count;
    u32 banks[1];
} BankFile;

static inline const Bank *first_bank(u32 file) {
    return (const Bank *)((const BankFile *)file)->banks[0];
}

/* Sound effects. A slot is the sound player's number for a sound, or -1. */
#define effect_count S32_AT(0x8008c1a0u)
#define sound_slot(sound) S16_AT(0x8010e270u + (u32)(sound) * 2)
#define NO_SLOT (-1)

#endif
