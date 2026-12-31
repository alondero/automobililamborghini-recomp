#include "host_presentation.h"
#include "race_world.h"
#include "sound_bank.h"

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

void shut_down_sounds(void);                       /* stops every sound effect */
void unload_music(void);
void stop_music(void);
void start_audio_thread(u32 scheduler, u32 task_queue, SynthesizerSetup *synthesizer, s32 priority,
                   const AudioFrameSetup *frame);
s32 unpack_asset(u32 rom, u32 target, s32 limit);      /* unpacks; the unpacked size */
void set_up_memory_pool(u32 heap, u32 memory, s32 size);
u32 pool_allocate(u32 source_name, s32 source_line, u32 heap, s32 count, s32 size);
/* Turns the offsets in a bank file into addresses. */
void relocate_bank_file(u32 bank_file, u32 samples_rom);
/* The sound player works on one selected sound at a time. */
void set_up_effect_player(u32 player, const SoundPlayerSetup *setup);
s32 prepare_sound(u32 player, u32 sound);       /* the new slot, or -1 when full */
void select_player_sound(u32 player, s32 slot);       /* select */
s32 selected_sound_state(u32 player);                  /* state, 0 when it is stopped */
void set_selected_echo(u32 player, s32 echo);
/* The song and its player. */
void set_up_song_player(u32 player, const MusicPlayerSetup *setup);
void open_midi_track(u32 sequence, u32 data, s32 size);
void find_track_time(u32 sequence, u32 mark, s32 tick);
void set_song_loop(u32 player, u32 start_mark, u32 end_mark, s32 times);
void set_song_track(u32 player, u32 sequence);
void set_song_bank(u32 player, u32 bank);
void set_song_volume(u32 player, s32 volume);
void play_song(u32 player);                 /* play */
void stop_song(u32 player);                 /* stop */
s32 song_state(u32 player);                  /* state, 0 once it has stopped */

/* Boot: starts the audio thread and reserves the files' memory. */
ENTRY void start_audio(u32 scheduler, u32 task_queue, s32 priority, s32 frame_retraces) {
    set_up_memory_pool(HEAP, HEAP_MEMORY, HEAP_SIZE);
    SynthesizerSetup synthesizer = {.virtual_voices = 32, .voices = 32, .updates = 50, .heap = HEAP, .effect = 2};
    const AudioFrameSetup frame = {22050, frame_retraces, 0x1000};
    start_audio_thread(scheduler, task_queue, &synthesizer, priority, &frame);
    effect_bank = pool_allocate(SOURCE_NAME(0), 68, HEAP, 1, EFFECT_BANK_SIZE);
    song_bank = pool_allocate(SOURCE_NAME(1), 70, HEAP, 1, SONG_SIZE);
    song_data = pool_allocate(SOURCE_NAME(2), 71, HEAP, 1, SONG_SIZE);
}

/* Boot: unpacks the bank of the sound effects and gives every sound a slot. */
ENTRY void load_effect_bank(u32 bank_rom, u32 samples_rom) {
    if (effect_count != 0) shut_down_sounds();
    unpack_asset(bank_rom, effect_bank, 0);
    sound_player_setup.sounds = 86;
    sound_player_setup.events = 50;
    sound_player_setup.heap = HEAP;
    set_up_effect_player(sound_player_address, &sound_player_setup);
    relocate_bank_file(effect_bank, samples_rom);

    const Instrument *const effects = (const Instrument *)first_bank(effect_bank)->instruments[0];
    const s32 sounds = effects->sound_count;
    for (s32 sound = 0; (u32)sound < (u32)sounds; ++sound) {
        sound_slot(sound) = (s16)prepare_sound(sound_player_address, effects->sounds[sound]);
        if (sound_slot(sound) != NO_SLOT) ++effect_count;
    }
}

static s32 select_sound(s32 sound) {
    if (sound_slot(sound) == NO_SLOT) return 0;
    select_player_sound(sound_player_address, sound_slot(sound));
    return 1;
}

ENTRY void set_sound_echo(s32 sound, s32 echo) {
    if (select_sound(sound)) set_selected_echo(sound_player_address, (u8)echo);
}

/* Is the sound in use? */
ENTRY s32 sound_in_use(s32 sound) {
    return select_sound(sound) && selected_sound_state(sound_player_address) != 0;
}

/* Unpacks a song and prepares it to play over and over. The first one also
 * makes the player and loads the instruments, which every song shares. */
ENTRY void load_song(u32 song_rom, u32 bank_rom, u32 samples_rom) {
    if (song_ready != 0) unload_music();
    if (song_ready == 0) {
        const MusicPlayerSetup setup = {.voices = 16, .events = 50, .channels = 16, .heap = HEAP};
        set_up_song_player(music_player, &setup);
        unpack_asset(bank_rom, song_bank, 0);
        relocate_bank_file(song_bank, samples_rom);
    }
    const s32 size = unpack_asset(song_rom, song_data, 0);
    open_midi_track(song, song_data, size);
    find_track_time(song, SONG_START, 0);
    find_track_time(song, SONG_END, -1);
    set_song_loop(music_player, SONG_START, SONG_END, FOR_EVER);
    set_song_track(music_player, song);
    set_song_bank(music_player, (u32)first_bank(song_bank));
    song_ready = 1;
}

/* Ends the song. The player and the instruments stay. */
ENTRY void unload_music(void) { stop_music(); }

ENTRY void start_music(s32 volume) {
    if (music_playing != 0) return;
    music_playing = 1;
    set_song_volume(music_player, (s16)lambo_music(MUSIC_START, (s16)volume));
    play_song(music_player);
}

/* Returns when the music has stopped. The audio thread stops it. */
ENTRY void stop_music(void) {
    if (music_playing == 0) return;
    music_playing = 0;
    lambo_music(MUSIC_STOP, 0);
    stop_song(music_player);
    while (song_state(music_player) != 0) {}
}

ENTRY void set_music_volume(s32 volume) {
    if (music_playing != 0) set_song_volume(music_player, (s16)lambo_music(MUSIC_VOLUME, (s16)volume));
}

/* Once per update: a setting changed, or a recording that played in place of the song
 * broke off. */
__attribute__((noinline)) void refresh_music(void) {
    const s32 volume = lambo_music_refresh();
    if (volume >= 0 && music_playing != 0) set_song_volume(music_player, (s16)volume);
}
