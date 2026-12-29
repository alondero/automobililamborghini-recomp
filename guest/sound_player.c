#include "race_world.h"

/* Recovered USA audio library, effect player: runtime 0x80075D10..0x80076A5C
 * without the bank reader's instrument part (guest/song_data.c). The game sets
 * up sounds and posts events for them. The mixer calls the player when an
 * event is due, and the player changes the voices. Volumes and pans have seven
 * bits, times are microseconds. Evidence: docs/audio-code-source.md. */

typedef struct Link {
    struct Link *next, *previous;
} Link;

typedef struct {
    Link link;
    s32 delay;                  /* after the event before it */
    s16 type;
    struct SoundState *sound;
    u32 value[2];
} QueuedEvent;
_Static_assert(sizeof(QueuedEvent) == 28, "QueuedEvent stride");

typedef struct {
    Link free;
    Link waiting;
    s32 unknown_10;
} EventQueue;

typedef struct {
    s32 attack_time, decay_time, release_time;
    u8 attack_volume, decay_volume;
} Envelope;

/* A sound of a bank file. */
typedef struct {
    Envelope *envelope;
    u32 key_range;
    u32 wave;
    u8 pan, volume;
} Sound;

typedef struct {
    u32 unknown_00[7];
} Voice;

typedef struct SoundState {
    Voice voice;
    const Sound *sound;         /* 0x1c: 0 for a free place */
    s16 priority;
    f32 pitch;                  /* 0x24: 1 is the recorded pitch */
    s32 state;                  /* 0x28 */
    s16 volume;                 /* 0x2c: 0..32767 */
    u8 pan;                     /* 64 is the middle */
    u8 echo;
} SoundState;
_Static_assert(sizeof(SoundState) == 48, "SoundState stride");
enum { SOUND_STOPPED = 0, SOUND_PLAYING = 1, SOUND_ENDING = 2 };

/* Events of this player. */
enum {
    SOUND_PLAY = 0, SOUND_STOP = 1, SOUND_PAN = 2, SOUND_VOLUME = 3, SOUND_PITCH = 4,
    SOUND_IDLE = 5, SOUND_DECAY = 6, SOUND_END = 7, SOUND_ECHO = 8,
};
typedef struct {
    s16 type;
    SoundState *sound;
    union { s16 volume; f32 pitch; u8 level; } value;
    u32 unknown_0c;
} SoundEvent;
_Static_assert(sizeof(SoundEvent) == 16, "SoundEvent size");

typedef struct SoundPlayer SoundPlayer;
/* The mixer knows the first 20 bytes of every player. */
struct SoundPlayer {
    SoundPlayer *next_player;
    SoundPlayer *self;
    u32 due_now;                /* called by the mixer: run_effect_player */
    u8 unknown_0c[8];
    EventQueue queue;           /* 0x14 */
    SoundEvent event;           /* 0x28: the one due next */
    u32 mixer;                  /* 0x38 */
    s32 selected;               /* 0x3c: the sound the game's calls are about */
    SoundState *sounds;         /* 0x40 */
    s32 sound_count;
    s32 idle_time;              /* 0x48 */
    s32 wait;                   /* 0x4c */
    s32 time;                   /* 0x50 */
};
_Static_assert(__builtin_offsetof(SoundPlayer, mixer) == 0x38, "SoundPlayer mixer");
_Static_assert(__builtin_offsetof(SoundPlayer, time) == 0x50, "SoundPlayer time");

typedef struct {
    u32 sound_count, event_count;
    u32 pool;
} PlayerSetup;

typedef struct {
    s16 priority, unknown_02;
    u8 fixed_pitch;
} VoiceSetup;

#define PLAYER_ENTRY 0x80075d9cu    /* runtime address of run_effect_player */
#define IDLE_TIME 16000
#define LONGEST 0x7fffffff
#define FULL_LEVEL 127
#define MIDDLE 64
#define FULL_VOLUME 0x7fff
#define VOLUME_TIME 1000
#define SLOWEST 0.0001              /* the lowest pitch ratio */
#define FOR_EVER (-1)
#define NO_SOUND (-1)
#define INTERRUPTS_OFF 1u

u32 osSetIntMask_recomp(u32 mask);
void unlink_list_item(Link *item);                             /* takes it out of its list */
void link_list_item_after(Link *item, Link *after);
u32 pool_allocate(u32 file, s32 line, u32 pool, s32 count, s32 item_size);
void post_event(EventQueue *queue, const SoundEvent *event, s32 delay);  /* posts it */
s32 take_next_event(EventQueue *queue, SoundEvent *event);    /* takes the next one */
void set_up_event_queue(EventQueue *queue, u32 items, s32 count);
void add_player_to_mixer(u32 mixer, SoundPlayer *player);         /* adds it to the mixer */
void remove_player_from_mixer(u32 mixer, SoundPlayer *player);         /* takes it off */
s32 borrow_microcode_voice(u32 mixer, Voice *voice, const VoiceSetup *setup);
void set_voice_wave(u32 mixer, Voice *voice, u32 wave);
void set_voice_pan(u32 mixer, Voice *voice, s32 pan);
void fade_voice_volume(u32 mixer, Voice *voice, s32 volume, s32 microseconds);
void set_voice_pitch(u32 mixer, Voice *voice, f32 ratio);
void set_voice_echo(u32 mixer, Voice *voice, s32 echo);
void stop_voice(u32 mixer, Voice *voice);                /* stops it */
void return_microcode_voice(u32 mixer, Voice *voice);                /* gives it back */

/* Drops every waiting event of one sound. The events after them keep their time. */
static void drop_events(EventQueue *queue, const SoundState *sound) {
    const u32 mask = osSetIntMask_recomp(INTERRUPTS_OFF);
    QueuedEvent *item = (QueuedEvent *)queue->waiting.next, *later;
    for (; item != 0; item = later) {
        later = (QueuedEvent *)item->link.next;
        if (item->sound != sound) continue;
        if (later != 0) later->delay += item->delay;
        unlink_list_item(&item->link);
        link_list_item_after(&item->link, &queue->free);
    }
    osSetIntMask_recomp(mask);
}

/* The original is private to the player below: its compiler passed the queue in
 * s2 and the sound in s3. The player here has its own copy. */
__attribute__((noinline, section(".recomp_patch")))
void drop_sound_events(void) {
    register EventQueue *queue __asm__("$4");
    register const SoundState *sound __asm__("$5");
    __asm__ volatile("move %0, $18\n\tmove %1, $19" : "=&r"(queue), "=&r"(sound));
    drop_events(queue, sound);
}

/* A high pitch plays the wave faster, so its envelope is shorter. */
static s32 stretched(s32 time, f32 pitch) {
    const f64 microseconds = (f32)time / pitch;
    return 2147483647.0 < microseconds ? LONGEST : (s32)microseconds;
}

static s32 pan_of(const SoundState *state) {
    const s32 pan = state->pan + state->sound->pan - MIDDLE;
    return pan <= 0 ? 0 : pan >= FULL_LEVEL ? FULL_LEVEL : pan;
}

static s32 volume_of(const SoundState *state, s32 envelope_volume) {
    return (s16)(envelope_volume * state->volume / FULL_LEVEL);
}

static void post(SoundPlayer *player, s32 type, SoundState *state, s32 delay) {
    SoundEvent event;
    event.type = (s16)type;
    event.sound = state;
    post_event(&player->queue, &event, delay);
}

static void begin_sound(SoundPlayer *player, SoundState *state) {
    const Sound *const sound = state->sound;
    VoiceSetup setup;
    s32 volume, pan, attack_time;
    f32 pitch;
    if (state->state != SOUND_STOPPED || sound == 0) return;
    setup.priority = state->priority;
    setup.unknown_02 = 0;
    setup.fixed_pitch = 0;
    borrow_microcode_voice(player->mixer, &state->voice, &setup);
    volume = volume_of(state, sound->envelope->attack_volume);
    pan = pan_of(state);
    pitch = state->pitch;
    attack_time = sound->envelope->attack_time;
    set_voice_wave(player->mixer, &state->voice, sound->wave);
    state->state = SOUND_PLAYING;
    set_voice_pan(player->mixer, &state->voice, pan);
    fade_voice_volume(player->mixer, &state->voice, volume, attack_time);
    set_voice_pitch(player->mixer, &state->voice, pitch);
    set_voice_echo(player->mixer, &state->voice, state->echo);
    post(player, SOUND_DECAY, state, stretched(sound->envelope->attack_time, state->pitch));
}

static void end_sound(SoundPlayer *player, SoundState *state) {
    stop_voice(player->mixer, &state->voice);
    return_microcode_voice(player->mixer, &state->voice);
    drop_events(&player->queue, state);
    state->state = SOUND_STOPPED;
}

static void fade_out_sound(SoundPlayer *player, SoundState *state) {
    s32 time;
    if (state->state != SOUND_PLAYING || state->sound == 0) return;
    time = stretched(state->sound->envelope->release_time, state->pitch);
    fade_voice_volume(player->mixer, &state->voice, 0, time);
    if (time == 0) {
        end_sound(player, state);
        return;
    }
    post(player, SOUND_END, state, time);
    state->state = SOUND_ENDING;
}

/* The attack is over. A sound that loops keeps its decay volume; any other
 * stops after its decay time. */
static void decay_sound(SoundPlayer *player, SoundState *state) {
    const Envelope *const envelope = state->sound->envelope;
    s32 time;
    if (envelope->decay_time == FOR_EVER) return;
    time = stretched(envelope->decay_time, state->pitch);
    fade_voice_volume(player->mixer, &state->voice, volume_of(state, envelope->decay_volume), time);
    post(player, SOUND_STOP, state, time);
}

static void run_event(SoundPlayer *player) {
    const SoundEvent *const event = &player->event;
    SoundState *const state = event->sound;
    switch (event->type) {
    case SOUND_PLAY:
        begin_sound(player, state);
        break;
    case SOUND_STOP:
        fade_out_sound(player, state);
        break;
    case SOUND_PAN:
        state->pan = event->value.level;
        if (state->state == SOUND_PLAYING && state->sound != 0)
            set_voice_pan(player->mixer, &state->voice, pan_of(state));
        break;
    case SOUND_VOLUME:
        state->volume = event->value.volume;
        if (state->state == SOUND_PLAYING && state->sound != 0)
            fade_voice_volume(player->mixer, &state->voice, volume_of(state, state->sound->envelope->decay_volume),
                          VOLUME_TIME);
        break;
    case SOUND_PITCH:
        state->pitch = event->value.pitch;
        if (state->pitch < SLOWEST) state->pitch = (f32)SLOWEST;
        if (state->state == SOUND_PLAYING) set_voice_pitch(player->mixer, &state->voice, state->pitch);
        break;
    case SOUND_DECAY:
        decay_sound(player, state);
        break;
    case SOUND_END:
        end_sound(player, state);
        break;
    case SOUND_ECHO:
        state->echo = event->value.level;
        if (state->state == SOUND_PLAYING) set_voice_echo(player->mixer, &state->voice, state->echo);
        break;
    }
}

/* Runs the events that are due and returns the time until the next one. The
 * idle event always comes back, so the queue is never empty. */
__attribute__((noinline, section(".recomp_patch")))
s32 run_effect_player(SoundPlayer *player) {
    do {
        if (player->event.type == SOUND_IDLE) {
            SoundEvent idle;
            idle.type = SOUND_IDLE;
            post_event(&player->queue, &idle, player->idle_time);
        } else {
            run_event(player);
        }
        player->wait = take_next_event(&player->queue, &player->event);
    } while (player->wait == 0);
    player->time += player->wait;
    return player->wait;
}

__attribute__((noinline, section(".recomp_patch")))
void set_up_effect_player(SoundPlayer *player, const PlayerSetup *setup) {
    SoundEvent idle;
    u32 i;
    player->selected = NO_SOUND;
    player->idle_time = IDLE_TIME;
    player->sound_count = (s32)setup->sound_count;
    player->sounds = (SoundState *)pool_allocate(0, 0, setup->pool, 1, (s32)(setup->sound_count * sizeof(SoundState)));
    for (i = 0; i < setup->sound_count; ++i) player->sounds[i].sound = 0;
    set_up_event_queue(&player->queue, pool_allocate(0, 0, setup->pool, 1, (s32)(setup->event_count * sizeof(QueuedEvent))),
                  (s32)setup->event_count);
    player->next_player = 0;
    player->due_now = PLAYER_ENTRY;
    player->self = player;
    player->mixer = mixer_address;
    add_player_to_mixer(player->mixer, player);
    idle.type = SOUND_IDLE;
    post_event(&player->queue, &idle, player->idle_time);
    player->wait = take_next_event(&player->queue, &player->event);
}

/* Prepares a sound of a bank in the first free place. Returns the place, or -1. */
__attribute__((noinline, section(".recomp_patch")))
s32 prepare_sound(SoundPlayer *player, const Sound *sound) {
    s32 place;
    for (place = 0; place < player->sound_count; place = (s16)(place + 1)) {
        SoundState *const state = &player->sounds[place];
        if (state->sound != 0) continue;
        state->sound = sound;
        state->priority = 5;
        state->state = SOUND_STOPPED;
        state->pan = MIDDLE;
        state->echo = 0;
        state->pitch = 1.0f;
        state->volume = (s16)(sound->volume * FULL_VOLUME / FULL_LEVEL);
        return place;
    }
    return NO_SOUND;
}

/* Frees a place. A sound that still plays keeps it. */
__attribute__((noinline, section(".recomp_patch")))
void free_sound(SoundPlayer *player, s32 place) {
    SoundState *const state = &player->sounds[(s16)place];
    if (state->state != SOUND_STOPPED) return;
    state->sound = 0;
    if (player->selected == (s16)place) player->selected = NO_SOUND;
}

__attribute__((noinline, section(".recomp_patch")))
void remove_effect_player(SoundPlayer *player) {
    remove_player_from_mixer(mixer_address, player);
}

/* The calls below act on the sound selected here. */
__attribute__((noinline, section(".recomp_patch")))
void select_player_sound(SoundPlayer *player, s32 place) {
    player->selected = (s16)place;
}

__attribute__((noinline, section(".recomp_patch")))
s32 selected_sound_state(SoundPlayer *player) {
    return player->sounds[player->selected].state;
}

__attribute__((noinline, section(".recomp_patch")))
void set_selected_pitch(SoundPlayer *player, f32 pitch) {
    SoundEvent event;
    event.type = SOUND_PITCH;
    event.sound = &player->sounds[player->selected];
    event.value.pitch = pitch;
    post_event(&player->queue, &event, 0);
}

__attribute__((noinline, section(".recomp_patch")))
void set_selected_echo(SoundPlayer *player, s32 echo) {
    SoundEvent event;
    event.type = SOUND_ECHO;
    event.sound = &player->sounds[player->selected];
    event.value.level = (u8)echo;
    post_event(&player->queue, &event, 0);
}

__attribute__((noinline, section(".recomp_patch")))
void set_selected_pan(SoundPlayer *player, s32 pan) {
    SoundEvent event;
    event.type = SOUND_PAN;
    event.sound = &player->sounds[player->selected];
    event.value.level = (u8)pan;
    post_event(&player->queue, &event, 0);
}

__attribute__((noinline, section(".recomp_patch")))
void set_selected_volume(SoundPlayer *player, s32 volume) {
    SoundEvent event;
    event.type = SOUND_VOLUME;
    event.sound = &player->sounds[player->selected];
    event.value.volume = (s16)volume;
    post_event(&player->queue, &event, 0);
}

__attribute__((noinline, section(".recomp_patch")))
void play_selected_sound(SoundPlayer *player) {
    SoundState *const state = &player->sounds[player->selected];
    if (state->state == SOUND_STOPPED) post(player, SOUND_PLAY, state, 0);
}

__attribute__((noinline, section(".recomp_patch")))
void play_selected_sound_later(SoundPlayer *player, s32 delay) {
    post(player, SOUND_PLAY, &player->sounds[player->selected], delay);
}

__attribute__((noinline, section(".recomp_patch")))
void stop_selected_sound(SoundPlayer *player) {
    post(player, SOUND_STOP, &player->sounds[player->selected], 0);
}

/* A bank file: magic number, then the offsets of its banks. */
#define BANK_MAGIC 0x4231           /* "B1" */
typedef struct {
    s16 instrument_count;
    u8 located;
    s32 sample_rate;
    u32 percussion;
    u32 instruments[1];
} Bank;
typedef struct {
    s16 magic, bank_count;
    u32 banks[1];
} BankFile;

void relocate_instrument(u32 instrument, u32 file, u32 unused, u32 samples);

/* Turns the offsets of a loaded bank file into addresses. Marks in the file
 * keep parts that several entries share from being moved twice. */
__attribute__((noinline, section(".recomp_patch")))
void relocate_bank_file(BankFile *file, u32 samples) {
    const u32 base = (u32)file;
    s32 i, instrument;
    if (file->magic != BANK_MAGIC) return;
    for (i = 0; i < file->bank_count; ++i) {
        Bank *bank;
        file->banks[i] += base;
        bank = (Bank *)file->banks[i];
        if (bank == 0 || bank->located) continue;
        bank->located = 1;
        if (bank->percussion != 0) {
            bank->percussion += base;
            relocate_instrument(bank->percussion, base, 0, samples);
        }
        for (instrument = 0; instrument < bank->instrument_count; ++instrument) {
            bank->instruments[instrument] += base;
            if (bank->instruments[instrument] != 0) relocate_instrument(bank->instruments[instrument], base, 0, samples);
        }
    }
}
