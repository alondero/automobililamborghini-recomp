#include "race_world.h"

/* Recovered USA sound startup and music control, runtime 0x80066010..
 * 0x800662B4, 0x80066728..0x800667A0 and 0x80066828..0x80066B64. The game thread
 * calls them. The sound effect requests between them are guest/sound_effects.c,
 * and the audio thread is guest/audio_thread.c.
 * Evidence: docs/audio-code-source.md. */

#define ENTRY __attribute__((noinline, section(".recomp_patch")))

/* One heap serves the whole sound system. Nothing is ever freed. */
#define HEAP 0x8010e240u
#define HEAP_MEMORY 0x800cfa40u
#define HEAP_SIZE 0x3e800
#define EFFECT_BANK_SIZE 0x5000
#define SONG_SIZE 0xa000
#define effect_bank U32_AT(0x8010e250u)         /* unpacked files in the heap */
#define song_data U32_AT(0x8010e254u)
#define song_bank U32_AT(0x8010e258u)
/* The heap takes the name and line of each request; one copy of the name each. */
#define SOURCE_NAME(request) (0x8008e910u + (request) * 12u)    /* LIB_Audio.c */

/* Sound effects. A slot is the sound player's number for a sound, or -1. */
#define sound_count S32_AT(0x8008c1a0u)
#define sound_player U32_AT(0x8008c1acu)
#define sound_slot(sound) S16_AT(0x8010e270u + (u32)(sound) * 2)
#define NO_SLOT (-1)
typedef struct {
    s32 sounds, events;
    u32 heap;
} SoundPlayerSetup;
#define sound_player_setup (*(SoundPlayerSetup *)0x8010e260u)

/* Music: one song in standard MIDI format, and one player for it. */
#define song_ready S32_AT(0x8008c1a4u)          /* the player and its bank exist */
#define music_playing S32_AT(0x8008c1a8u)
#define music_player U32_AT(0x8008c1b0u)
#define song U32_AT(0x8008c1b4u)
#define SONG_START 0x8010e320u                  /* two marks in the song */
#define SONG_END 0x8010e330u
#define FOR_EVER (-1)
typedef struct {
    s32 voices, events;
    u8 channels;
    u8 unknown_09;          /* the original leaves this one unset */
    u32 heap;
    u32 callback[3];
} MusicPlayerSetup;
_Static_assert(sizeof(MusicPlayerSetup) == 0x1c, "MusicPlayerSetup");

typedef struct {
    s32 virtual_voices, voices, updates;
    s32 unknown_0c;         /* the original leaves this one unset */
    u32 sample_callback;
    u32 heap;
    s32 output_rate;
    u8 effect;              /* kind of the echo */
} SynthesizerSetup;
_Static_assert(__builtin_offsetof(SynthesizerSetup, effect) == 0x1c, "effect");
typedef struct {
    s32 output_rate, frame_retraces, command_limit;
} AudioFrameSetup;

void func_80066EB4(void);                       /* stops every sound effect */
void func_80067630(void);
void func_800676B4(void);
void func_80067770(u32 scheduler, u32 task_queue, SynthesizerSetup *synthesizer, s32 priority,
                   const AudioFrameSetup *frame);
s32 func_80068390(u32 rom, u32 target, s32 limit);      /* unpacks; the unpacked size */
void func_80076870(u32 heap, u32 memory, s32 size);
u32 func_800768B0(u32 source_name, s32 source_line, u32 heap, s32 count, s32 size);
/* Turns the offsets in a bank file into addresses. */
void func_80077124(u32 bank_file, u32 samples_rom);
/* The sound player works on one selected sound at a time. */
void func_80076EE4(u32 player, const SoundPlayerSetup *setup);
s32 func_80077270(u32 player, u32 sound);       /* the new slot, or -1 when full */
void func_80077390(u32 player, s32 slot);       /* select */
s32 func_800773B0(u32 player);                  /* state, 0 when it is stopped */
void func_80077430(u32 player, s32 echo);
/* The song and its player. */
void func_80078E14(u32 player, const MusicPlayerSetup *setup);
void func_800794E8(u32 sequence, u32 data, s32 size);
void func_800791B8(u32 sequence, u32 mark, s32 tick);
void func_800795C0(u32 player, u32 start_mark, u32 end_mark, s32 times);
void func_80079600(u32 player, u32 sequence);
void func_80079640(u32 player, u32 bank);
void func_80079680(u32 player, s32 volume);
void func_800796C0(u32 player);                 /* play */
void func_800796F0(u32 player);                 /* stop */
s32 func_80079720(u32 player);                  /* state, 0 once it has stopped */

/* Boot: starts the audio thread and reserves the files' memory. */
ENTRY void func_80066C10(u32 scheduler, u32 task_queue, s32 priority, s32 frame_retraces) {
    func_80076870(HEAP, HEAP_MEMORY, HEAP_SIZE);
    SynthesizerSetup synthesizer = {.virtual_voices = 32, .voices = 32, .updates = 50, .heap = HEAP, .effect = 2};
    const AudioFrameSetup frame = {22050, frame_retraces, 0x1000};
    func_80067770(scheduler, task_queue, &synthesizer, priority, &frame);
    effect_bank = func_800768B0(SOURCE_NAME(0), 68, HEAP, 1, EFFECT_BANK_SIZE);
    song_bank = func_800768B0(SOURCE_NAME(1), 70, HEAP, 1, SONG_SIZE);
    song_data = func_800768B0(SOURCE_NAME(2), 71, HEAP, 1, SONG_SIZE);
}

/* Boot: unpacks the bank of the sound effects and gives every sound a slot. */
ENTRY void func_80066D48(u32 bank_rom, u32 samples_rom) {
    if (sound_count != 0) func_80066EB4();
    func_80068390(bank_rom, effect_bank, 0);
    sound_player_setup.sounds = 86;
    sound_player_setup.events = 50;
    sound_player_setup.heap = HEAP;
    func_80076EE4(sound_player, &sound_player_setup);
    func_80077124(effect_bank, samples_rom);

    const u32 bank = U32_AT(effect_bank + 4);
    const u32 instrument = U32_AT(bank + 12);
    const s32 sounds = S16_AT(instrument + 14);
    for (s32 sound = 0; (u32)sound < (u32)sounds; ++sound) {
        sound_slot(sound) = (s16)func_80077270(sound_player, ((const u32 *)(instrument + 16))[sound]);
        if (sound_slot(sound) != NO_SLOT) ++sound_count;
    }
}

static s32 select_sound(s32 sound) {
    if (sound_slot(sound) == NO_SLOT) return 0;
    func_80077390(sound_player, sound_slot(sound));
    return 1;
}

ENTRY void func_80067328(s32 sound, s32 echo) {
    if (select_sound(sound)) func_80077430(sound_player, (u8)echo);
}

/* Is the sound in use? */
ENTRY s32 func_80067428(s32 sound) {
    return select_sound(sound) && func_800773B0(sound_player) != 0;
}

/* Unpacks a song and prepares it to play over and over. The first one also
 * makes the player and loads the instruments, which every song shares. */
ENTRY void func_800674C0(u32 song_rom, u32 bank_rom, u32 samples_rom) {
    if (song_ready != 0) func_80067630();
    if (song_ready == 0) {
        const MusicPlayerSetup setup = {.voices = 16, .events = 50, .channels = 16, .heap = HEAP};
        func_80078E14(music_player, &setup);
        func_80068390(bank_rom, song_bank, 0);
        func_80077124(song_bank, samples_rom);
    }
    const s32 size = func_80068390(song_rom, song_data, 0);
    func_800794E8(song, song_data, size);
    func_800791B8(song, SONG_START, 0);
    func_800791B8(song, SONG_END, -1);
    func_800795C0(music_player, SONG_START, SONG_END, FOR_EVER);
    func_80079600(music_player, song);
    func_80079640(music_player, U32_AT(song_bank + 4));
    song_ready = 1;
}

/* Ends the song. The player and the instruments stay. */
ENTRY void func_80067630(void) { func_800676B4(); }

ENTRY void func_80067658(s32 volume) {
    if (music_playing != 0) return;
    music_playing = 1;
    func_80079680(music_player, (s16)volume);
    func_800796C0(music_player);
}

/* Returns when the music has stopped. The audio thread stops it. */
ENTRY void func_800676B4(void) {
    if (music_playing == 0) return;
    music_playing = 0;
    func_800796F0(music_player);
    while (func_80079720(music_player) != 0) {}
}

ENTRY void func_80067720(s32 volume) {
    if (music_playing != 0) func_80079680(music_player, (s16)volume);
}
