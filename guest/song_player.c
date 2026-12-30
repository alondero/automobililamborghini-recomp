#include "race_world.h"

/* Recovered USA audio library, song player: runtime 0x80076A60..0x80078394 and
 * 0x800789C0..0x80078B20. It plays one MIDI track with the instruments of a
 * bank. The mixer calls it when an event is due; it reads the track one event
 * ahead and changes the voices. Values have seven bits as in MIDI, times are
 * microseconds. Evidence: docs/audio-code-source.md. */

typedef struct Link {
    struct Link *next, *previous;
} Link;

typedef struct {
    u32 unknown_00[4];
    struct Note *note;          /* 0x10: the note that uses this voice */
    u32 unknown_14[2];
} Voice;
_Static_assert(sizeof(Voice) == 28, "Voice size");

/* Events of this player. */
enum {
    SONG_TRACK = 0,             /* the next event of the track is due */
    SONG_MIDI = 2, SONG_NOTE_END = 5, SONG_ENVELOPE = 6, SONG_TEMPO = 7, SONG_IDLE = 9, SONG_VOLUME = 10,
    SONG_LOOP = 11, SONG_PRIORITY = 12, SONG_SET_TRACK = 13, SONG_SET_BANK = 14, SONG_PLAY = 15,
    SONG_ENDED = 16, SONG_STOP = 17, SONG_TREMOLO = 22, SONG_VIBRATO = 23,
};
typedef struct {
    s16 type;
    union {
        struct { u32 ticks; u8 bytes[6]; } midi;
        struct { Voice *voice; s32 time; u8 volume; } note;
        struct { struct Note *note; u32 wobble; u8 channel; } wobble;
        struct { const struct Marker *start, *end; s32 count; } loop;
        struct { u8 channel, priority; } priority;
        s16 volume;
        struct Track *track;
        struct Bank *bank;
    } data;
} SongEvent;
_Static_assert(sizeof(SongEvent) == 16, "SongEvent size");
enum { TRACK_MIDI = 1, TRACK_TEMPO = 3, TRACK_END = 4 };    /* types the track reader returns */

typedef struct {
    Link link;
    s32 delay;                  /* after the event before it */
    SongEvent event;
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

typedef struct {
    u8 lowest_velocity, highest_velocity, lowest_key, highest_key;
    u8 base_key;                /* played at the recorded pitch */
    s8 detune;                  /* hundredths of a semitone */
} KeyRange;

typedef struct {
    const Envelope *envelope;
    const KeyRange *range;
    u32 wave;
    u8 pan, volume;
} Sound;

/* A slow change of volume or pitch. The game supplies the functions. */
typedef struct {
    u8 kind, rate, depth, delay;
} Wobble;

typedef struct {
    u8 volume, pan, priority, located;
    Wobble tremolo, vibrato;    /* of the volume and of the pitch */
    s16 bend_range;             /* hundredths of a semitone */
    s16 sound_count;
    const Sound *sounds[1];     /* sorted by key, then velocity */
} Instrument;

typedef struct Bank {
    s16 instrument_count;
    s16 unknown_02;
    s32 sample_rate;
    const Instrument *percussion;
    const Instrument *instruments[1];
} Bank;

typedef struct Marker {
    u8 *cursor;
    u32 ticks, next_ticks;
} Marker;

typedef struct Track {
    u8 unknown_00[0x14];
    f32 beat_per_tick;
} Track;

typedef struct {
    const Instrument *instrument;
    s16 bend_range;
    u8 unknown_06;              /* only ever cleared */
    u8 pan, priority, volume, echo, pedal;
    f32 bend;                   /* pitch ratio of the bend wheel */
} Channel;
_Static_assert(sizeof(Channel) == 16, "Channel stride");

enum { PHASE_ATTACK = 0, PHASE_DECAY = 1, PHASE_RELEASE = 3 };
/* What holds a note: its key, or the pedal at the moment it began. */
enum { HELD_KEY = 0, HELD_PEDAL = 2, HELD_NOT = 3, HELD_PEDAL_ONLY = 4 };
#define HAS_TREMOLO 1
#define HAS_VIBRATO 2

typedef struct Note {
    struct Note *next;
    Voice voice;                /* 0x04 */
    const Sound *sound;         /* 0x20 */
    s32 envelope_end;           /* 0x24: time when the volume change is over */
    f32 pitch, vibrato;         /* 0x28 */
    u8 envelope_volume;         /* 0x30 */
    u8 channel, key, velocity, phase, held, tremolo, wobbles;
} Note;
_Static_assert(sizeof(Note) == 56, "Note stride");
#define NOTE_OF(voice_address) ((Note *)((u32)(voice_address) - 4))

typedef struct SongPlayer SongPlayer;
/* The mixer knows the first 20 bytes of every player. */
struct SongPlayer {
    SongPlayer *next_player;
    SongPlayer *self;
    u32 due_now;                /* called by the mixer: run_song_player */
    u8 unknown_0c[8];
    u32 mixer;                  /* 0x14 */
    Track *track;               /* 0x18 */
    s32 time;                   /* 0x1c */
    const Bank *bank;           /* 0x20 */
    s32 tick_time;              /* 0x24 */
    s32 wait;                   /* 0x28 */
    s32 state;                  /* 0x2c */
    s16 unknown_30;             /* 255, never read */
    s16 volume;                 /* 0x32: 0..32767 */
    u8 channel_count;           /* 0x34 */
    u8 unknown_35;
    SongEvent event;            /* 0x38: the one due next */
    EventQueue queue;           /* 0x48 */
    s32 idle_time;              /* 0x5c */
    Channel *channels;          /* 0x60 */
    Note *first_note, *last_note;
    Note *free_notes;           /* 0x6c */
    /* The game's wobble functions. Start and change return the time until the
     * next change; start returns 0 for a wobble that stays as it is. */
    s32 (*start_wobble)(u32 *wobble, f32 *value, s32 kind, s32 rate, s32 depth, s32 delay);
    s32 (*change_wobble)(u32 wobble, f32 *value);
    void (*end_wobble)(u32 wobble);
    const Marker *loop_start, *loop_end;    /* 0x7c */
    s32 loop_count;             /* 0x84: -1 for ever */
};
_Static_assert(__builtin_offsetof(SongPlayer, event) == 0x38, "SongPlayer event");
_Static_assert(__builtin_offsetof(SongPlayer, start_wobble) == 0x70, "SongPlayer wobble");
_Static_assert(__builtin_offsetof(SongPlayer, loop_count) == 0x84, "SongPlayer loop");
enum { SONG_STOPPED = 0, SONG_PLAYING = 1, SONG_ENDING = 2 };

typedef struct {
    s32 note_count, event_count;
    u8 channel_count, unknown_09;
    u32 pool;
    s32 (*start_wobble)(u32 *, f32 *, s32, s32, s32, s32);
    s32 (*change_wobble)(u32, f32 *);
    void (*end_wobble)(u32);
} PlayerSetup;

typedef struct {
    s16 priority, unknown_02;
    u8 fixed_pitch;
} VoiceSetup;

#define PLAYER_ENTRY 0x80077a7cu    /* runtime address of run_song_player */
#define IDLE_TIME 16000
#define DEFAULT_TICK_TIME 488       /* 1024 ticks a beat at 120 beats a minute */
#define DEFAULT_BEAT_TIME 500000.0f
#define SHORTEST_CHANGE 1000
#define STOP_TIME 50000             /* the fade of every note when a song stops */
#define AFTER_ALL 0x7fffffff
#define FOR_EVER (-1)
#define PERCUSSION_CHANNEL 9
#define MIDDLE 64
#define FULL_LEVEL 127
#define PEDAL_DOWN 64
#define META 0xff
#define META_TEMPO 0x51

enum {
    MIDI_NOTE_OFF = 0x80, MIDI_NOTE_ON = 0x90, MIDI_KEY_PRESSURE = 0xa0, MIDI_CONTROL = 0xb0, MIDI_PROGRAM = 0xc0,
    MIDI_PRESSURE = 0xd0, MIDI_BEND = 0xe0,
};
enum { CONTROL_VOLUME = 7, CONTROL_PAN = 10, CONTROL_PRIORITY = 16, CONTROL_PEDAL = 64, CONTROL_ECHO = 91 };

void unlink_list_item(Link *item);                             /* takes it out of its list */
void link_list_item_after(Link *item, Link *after);
u32 pool_allocate(u32 file, s32 line, u32 pool, s32 count, s32 item_size);
void drop_events_of_type(EventQueue *queue, s32 type);            /* drops the events of a type */
void post_event(EventQueue *queue, const SongEvent *event, s32 delay);   /* posts it */
s32 take_next_event(EventQueue *queue, SongEvent *event);     /* takes the next one */
void set_up_event_queue(EventQueue *queue, u32 items, s32 count);
void add_player_to_mixer(u32 mixer, SongPlayer *player);          /* adds it to the mixer */
void go_to_track_place(Track *track, const Marker *marker);     /* goes to a marked place */
s32 track_ticks(const Track *track);                      /* ticks read so far */
void read_track_event(Track *track, SongEvent *event);         /* reads the next event */
s32 ticks_to_next_event(Track *track, s32 *ticks);                /* time to it; 0 at the end */
s32 borrow_microcode_voice(u32 mixer, Voice *voice, const VoiceSetup *setup);
void set_voice_pan(u32 mixer, Voice *voice, s32 pan);
void fade_voice_volume(u32 mixer, Voice *voice, s32 volume, s32 microseconds);
void set_voice_pitch(u32 mixer, Voice *voice, f32 ratio);
void set_voice_echo(u32 mixer, Voice *voice, s32 echo);
void stop_voice(u32 mixer, Voice *voice);                /* stops it */
void return_microcode_voice(u32 mixer, Voice *voice);                /* gives it back */
f32 cents_to_pitch_ratio(s32 cents);
void start_voice(u32 mixer, Voice *voice, u32 wave, f32 ratio, s32 volume, s32 pan, s32 echo, s32 microseconds);
void set_voice_priority(u32 mixer, Voice *voice, s32 priority);

/* --- Channels ----------------------------------------------------------- */

__attribute__((noinline, section(".recomp_patch")))
void set_channel_instrument(SongPlayer *player, const Instrument *instrument, s32 number) {
    Channel *const channel = &player->channels[number];
    channel->instrument = instrument;
    channel->pan = instrument->pan;
    channel->volume = instrument->volume;
    channel->priority = instrument->priority;
    channel->bend_range = instrument->bend_range;
}

__attribute__((noinline, section(".recomp_patch")))
void reset_channel(SongPlayer *player, s32 number) {
    Channel *const channel = &player->channels[number];
    channel->unknown_06 = 0;
    channel->echo = 0;
    channel->pan = MIDDLE;
    channel->volume = FULL_LEVEL;
    channel->priority = 5;
    channel->pedal = 0;
    channel->bend_range = 200;
    channel->bend = 1.0f;
}

/* Gives every channel the first instrument of a bank, and the percussion to
 * its own channel. An original slip: the call that should reset that channel
 * names the one after the last, so it writes past the channel table. */
__attribute__((noinline, section(".recomp_patch")))
void set_up_channels_for_bank(SongPlayer *player, const Bank *bank) {
    const Instrument *const *first = bank->instruments;
    s32 number;
    while (*first == 0) ++first;
    for (number = 0; number < player->channel_count; ++number) {
        reset_channel(player, number);
        set_channel_instrument(player, *first, number);
    }
    if (bank->percussion != 0) {
        reset_channel(player, number);
        set_channel_instrument(player, bank->percussion, PERCUSSION_CHANNEL);
    }
}

__attribute__((noinline, section(".recomp_patch")))
void reset_channels(SongPlayer *player) {
    s32 number;
    for (number = 0; number < player->channel_count; ++number) {
        player->channels[number].instrument = 0;
        reset_channel(player, number);
    }
}

/* --- Values of a note --------------------------------------------------- */

/* Time left of the note's volume change, so a new volume arrives with it. */
__attribute__((noinline, section(".recomp_patch")))
s32 volume_change_time_left(const Note *note, s32 time) {
    const s32 left = note->envelope_end - time;
    return left < 0 ? SHORTEST_CHANGE : left;
}

/* Seven factors, 0..32767. */
__attribute__((noinline, section(".recomp_patch")))
s32 note_volume(const Note *note, const SongPlayer *player) {
    const s32 of_note = note->tremolo * note->velocity * note->envelope_volume >> 6;
    const s32 of_channel =
        player->channels[note->channel].volume * note->sound->volume * player->volume >> 14;
    return (s16)((u32)of_note * (u32)of_channel >> 15);
}

__attribute__((noinline, section(".recomp_patch")))
s32 note_pan(const Note *note, const SongPlayer *player) {
    const s32 pan = player->channels[note->channel].pan + note->sound->pan - MIDDLE;
    return pan <= 0 ? 0 : pan >= FULL_LEVEL ? FULL_LEVEL : pan;
}

static void send_volume(SongPlayer *player, Note *note) {
    const s32 volume = note_volume(note, player);
    fade_voice_volume(player->mixer, &note->voice, volume, volume_change_time_left(note, player->time));
}

static f32 pitch_of(const SongPlayer *player, const Note *note, s32 channel) {
    return player->channels[channel].bend * (note->pitch * note->vibrato);
}

/* --- Notes -------------------------------------------------------------- */

static void drop_event(SongPlayer *player, QueuedEvent *item) {
    QueuedEvent *const later = (QueuedEvent *)item->link.next;
    if (later != 0) later->delay += item->delay;
    unlink_list_item(&item->link);
    link_list_item_after(&item->link, &player->queue.free);
}

/* Fades a note out and posts its end. A note in its attack loses the event
 * that would begin the decay. */
__attribute__((noinline, section(".recomp_patch")))
void release_note(SongPlayer *player, Voice *voice, s32 time) {
    Note *const note = voice->note;
    SongEvent end;
    if (note->phase == PHASE_ATTACK) {
        QueuedEvent *item = (QueuedEvent *)player->queue.waiting.next, *later;
        for (; item != 0; item = later) {
            later = (QueuedEvent *)item->link.next;
            if (item->event.type == SONG_ENVELOPE && item->event.data.note.voice == voice) drop_event(player, item);
        }
    }
    note->velocity = 0;
    note->phase = PHASE_RELEASE;
    note->envelope_volume = 0;
    note->envelope_end = player->time + time;
    set_voice_priority(player->mixer, voice, 0);
    fade_voice_volume(player->mixer, voice, 0, time);
    end.type = SONG_NOTE_END;
    end.data.note.voice = voice;
    post_event(&player->queue, &end, time);
}

/* Tells whether a note must be released to end within a time. An end that is
 * waiting for later is taken back; one that comes in time stands. */
__attribute__((noinline, section(".recomp_patch")))
s32 check_note_end(SongPlayer *player, const Voice *voice, s32 time) {
    QueuedEvent *item = (QueuedEvent *)player->queue.waiting.next;
    s32 due = 0;
    for (; item != 0; item = (QueuedEvent *)item->link.next) {
        due += item->delay;
        if (item->event.type != SONG_NOTE_END || item->event.data.note.voice != voice) continue;
        if (time >= due) return 0;
        drop_event(player, item);
        return 1;
    }
    return 1;
}

/* Puts the note of a voice back with the free ones. */
__attribute__((noinline, section(".recomp_patch")))
void free_note(SongPlayer *player, Voice *voice) {
    Note *note, *before = 0;
    for (note = player->first_note; note != 0; before = note, note = note->next) {
        if (note != NOTE_OF(voice)) continue;
        if (before != 0) before->next = note->next;
        else player->first_note = note->next;
        if (player->last_note == note) player->last_note = before;
        note->next = player->free_notes;
        player->free_notes = note;
        return;
    }
}

/* The note a key holds on a channel, or 0. */
__attribute__((noinline, section(".recomp_patch")))
Note *find_key_note(const SongPlayer *player, s32 key, s32 channel) {
    Note *note;
    for (note = player->first_note; note != 0; note = note->next) {
        if (note->key == (u8)key && note->channel == (u8)channel && note->held != HELD_NOT &&
            note->held != HELD_PEDAL_ONLY)
            return note;
    }
    return 0;
}

/* Takes a free note, or returns 0. */
__attribute__((noinline, section(".recomp_patch")))
Note *take_free_note(SongPlayer *player, s32 key, s32 velocity, s32 channel) {
    Note *const note = player->free_notes;
    if (note == 0) return 0;
    player->free_notes = note->next;
    note->next = 0;
    if (player->first_note == 0) player->first_note = note;
    else player->last_note->next = note;
    player->last_note = note;
    note->channel = (u8)channel;
    note->key = (u8)key;
    note->velocity = (u8)velocity;
    note->voice.note = note;
    return note;
}

/* Finds the sound for a key and its velocity by halving the sorted table. */
__attribute__((noinline, section(".recomp_patch")))
const Sound *find_key_sound(const SongPlayer *player, s32 key_number, s32 key_velocity, s32 channel) {
    const Instrument *const instrument = player->channels[(u8)channel].instrument;
    const s32 key = (u8)key_number, velocity = (u8)key_velocity;
    s32 first = 1, last = instrument->sound_count;      /* counted from 1 */
    while (last >= first) {
        const s32 middle = (first + last) / 2;
        const Sound *const sound = instrument->sounds[middle - 1];
        const KeyRange *const range = sound->range;
        if (key >= range->lowest_key && key <= range->highest_key && velocity >= range->lowest_velocity &&
            velocity <= range->highest_velocity)
            return sound;
        if (key < range->lowest_key || (velocity < range->lowest_velocity && key <= range->highest_key))
            last = middle - 1;
        else
            first = middle + 1;
    }
    return 0;
}

/* Ends the tremolo and the vibrato of a note. */
__attribute__((noinline, section(".recomp_patch")))
void end_note_wobbles(SongPlayer *player, Note *note) {
    QueuedEvent *item = (QueuedEvent *)player->queue.waiting.next, *later;
    for (; item != 0; item = later) {
        const s32 type = item->event.type;
        later = (QueuedEvent *)item->link.next;
        if ((type != SONG_TREMOLO && type != SONG_VIBRATO) || item->event.data.wobble.note != note) continue;
        player->end_wobble(item->event.data.wobble.wobble);
        unlink_list_item(&item->link);
        if (later != 0) later->delay += item->delay;
        link_list_item_after(&item->link, &player->queue.free);
        note->wobbles &= (u8)~(type == SONG_TREMOLO ? HAS_TREMOLO : HAS_VIBRATO);
        if (note->wobbles == 0) return;
    }
}

static void end_note(SongPlayer *player, Voice *voice) {
    Note *const note = voice->note;
    stop_voice(player->mixer, voice);
    return_microcode_voice(player->mixer, voice);
    if (note->wobbles != 0) end_note_wobbles(player, note);
    free_note(player, voice);
}

/* --- The track ---------------------------------------------------------- */

/* Posts the time of the next track event, and goes back to the start of the
 * loop when that event lies at its end. The time is then still the one of the
 * event at the end. */
__attribute__((noinline, section(".recomp_patch")))
void post_next_track_event(SongPlayer *player) {
    Track *const track = player->track;
    SongEvent next;
    s32 ticks;
    if (player->state != SONG_PLAYING || track == 0) return;
    if (!ticks_to_next_event(track, &ticks)) return;
    if (player->loop_count != 0 && track_ticks(track) + ticks >= (s32)player->loop_end->next_ticks) {
        go_to_track_place(track, player->loop_start);
        if (player->loop_count != FOR_EVER) --player->loop_count;
    }
    next.type = SONG_TRACK;
    post_event(&player->queue, &next, player->tick_time * ticks);
}

__attribute__((noinline, section(".recomp_patch")))
void apply_tempo_event(const SongEvent *event, SongPlayer *player) {
    const u8 *const bytes = event->data.midi.bytes;
    if (bytes[0] != META || bytes[1] != META_TEMPO) return;
    if (player->track == 0) {
        player->tick_time = DEFAULT_TICK_TIME;
        return;
    }
    /* bytes[2] is the length, always 3 */
    player->tick_time = (s32)((f32)(s32)(bytes[3] << 16 | bytes[4] << 8 | bytes[5]) * player->track->beat_per_tick);
}

/* --- MIDI messages ------------------------------------------------------ */

static f32 start_wobble(SongPlayer *player, Note *note, s32 type, const Wobble *kind, f32 value, s32 channel) {
    SongEvent change;
    u32 wobble;
    s32 time;
    if (kind->kind == 0 || player->start_wobble == 0) return value;
    time = player->start_wobble(&wobble, &value, kind->kind, kind->rate, kind->depth, kind->delay);
    if (time == 0) return value;
    change.type = (s16)type;
    change.data.wobble.note = note;
    change.data.wobble.wobble = wobble;
    if (type == SONG_VIBRATO) change.data.wobble.channel = (u8)channel;
    post_event(&player->queue, &change, time);
    note->wobbles |= type == SONG_TREMOLO ? HAS_TREMOLO : HAS_VIBRATO;
    return value;
}

static void note_on(SongPlayer *player, s32 number, s32 key, s32 velocity) {
    const Sound *sound;
    const Instrument *instrument;
    Note *note;
    VoiceSetup setup;
    SongEvent decay;
    f32 pitch;
    s32 echo, pan, volume;
    if (player->state != SONG_PLAYING) return;
    sound = find_key_sound(player, key, velocity, number);
    if (sound == 0) return;
    setup.priority = player->channels[number].priority;
    setup.unknown_02 = 0;
    setup.fixed_pitch = 0;
    note = take_free_note(player, key, velocity, number);
    if (note == 0) return;
    borrow_microcode_voice(player->mixer, &note->voice, &setup);     /* may fail; the note is then silent */
    note->sound = sound;
    note->phase = PHASE_ATTACK;
    note->held = player->channels[number].pedal < PEDAL_DOWN ? HELD_KEY : HELD_PEDAL;
    note->pitch = cents_to_pitch_ratio((s16)((key - sound->range->base_key) * 100 + sound->range->detune));
    note->envelope_volume = sound->envelope->attack_volume;
    note->wobbles = 0;
    note->envelope_end = player->time + sound->envelope->attack_time;
    instrument = player->channels[number].instrument;
    note->tremolo = (u8)to_unsigned(start_wobble(player, note, SONG_TREMOLO, &instrument->tremolo, 127.0f, number));
    note->vibrato = start_wobble(player, note, SONG_VIBRATO, &instrument->vibrato, 1.0f, number);
    echo = player->channels[number].echo;
    pitch = player->channels[number].bend * note->pitch * note->vibrato;
    pan = note_pan(note, player);
    volume = note_volume(note, player);
    start_voice(player->mixer, &note->voice, sound->wave, pitch, volume, pan, echo, sound->envelope->attack_time);
    decay.type = SONG_ENVELOPE;
    decay.data.note.voice = &note->voice;
    decay.data.note.volume = sound->envelope->decay_volume;
    decay.data.note.time = sound->envelope->decay_time;
    post_event(&player->queue, &decay, sound->envelope->attack_time);
}

static void note_off(SongPlayer *player, s32 channel, s32 key) {
    Note *const note = find_key_note(player, key, channel);
    if (note == 0) return;
    if (note->held == HELD_PEDAL) {
        note->held = HELD_PEDAL_ONLY;
        return;
    }
    note->held = HELD_NOT;
    release_note(player, &note->voice, note->sound->envelope->release_time);
}

#define FOR_NOTES_OF(channel_number) \
    for (note = player->first_note; note != 0; note = note->next) \
        if (note->channel == (channel_number))

/* A pedal up releases the notes whose keys are up. */
static void move_pedal(SongPlayer *player, s32 channel, s32 value) {
    Note *note;
    player->channels[channel].pedal = (u8)value;
    FOR_NOTES_OF(channel) {
        if (note->held == HELD_NOT) continue;
        if (value >= PEDAL_DOWN) {
            if (note->held == HELD_KEY) note->held = HELD_PEDAL;
        } else if (note->held == HELD_PEDAL) {
            note->held = HELD_KEY;
        } else if (note->held == HELD_PEDAL_ONLY) {
            note->held = HELD_NOT;
            release_note(player, &note->voice, note->sound->envelope->release_time);
        }
    }
}

static void control(SongPlayer *player, s32 number, s32 controller, s32 value) {
    Channel *const channel = &player->channels[number];
    Note *note;
    switch (controller) {
    case CONTROL_VOLUME:
        channel->volume = (u8)value;
        FOR_NOTES_OF(number) {
            if (note->phase != PHASE_RELEASE) send_volume(player, note);
        }
        break;
    case CONTROL_PAN:
        channel->pan = (u8)value;
        FOR_NOTES_OF(number) set_voice_pan(player->mixer, &note->voice, note_pan(note, player));
        break;
    case CONTROL_PRIORITY:
        channel->priority = (u8)value;
        break;
    case CONTROL_PEDAL:
        move_pedal(player, number, value);
        break;
    case CONTROL_ECHO:
        channel->echo = (u8)value;
        FOR_NOTES_OF(number) set_voice_echo(player->mixer, &note->voice, value);
        break;
    }
}

static void bend(SongPlayer *player, s32 number, s32 position) {
    Channel *const channel = &player->channels[number];
    const f32 ratio = cents_to_pitch_ratio((position - 0x2000) * channel->bend_range / 0x2000);
    Note *note;
    channel->bend = ratio;
    FOR_NOTES_OF(number) set_voice_pitch(player->mixer, &note->voice, note->pitch * ratio * note->vibrato);
}

static void run_message(SongPlayer *player, const SongEvent *event) {
    const s32 status = event->data.midi.bytes[0];
    const s32 first = event->data.midi.bytes[1], second = event->data.midi.bytes[2];
    const s32 channel = status & 0x0f;
    Note *note;
    switch (status & 0xf0) {
    case MIDI_NOTE_ON:
        if (second != 0) {
            note_on(player, channel, first, second);
            break;
        }
        /* fall through: a note without velocity ends it */
    case MIDI_NOTE_OFF:
        note_off(player, channel, first);
        break;
    case MIDI_KEY_PRESSURE:
        note = find_key_note(player, first, channel);
        if (note == 0) break;
        note->velocity = (u8)second;
        send_volume(player, note);
        break;
    case MIDI_CONTROL:
        control(player, channel, first, second);
        break;
    case MIDI_PROGRAM:
        if (first < player->bank->instrument_count) set_channel_instrument(player, player->bank->instruments[first], channel);
        break;
    case MIDI_PRESSURE:
        FOR_NOTES_OF(channel) {
            note->velocity = (u8)first;
            send_volume(player, note);
        }
        break;
    case MIDI_BEND:
        bend(player, channel, (second << 7) + first);
        break;
    }
}

/* The original is private to the event handler below: its compiler passed the
 * player in s1. The handler here has its own copy. */
__attribute__((noinline, section(".recomp_patch")))
void handle_midi_message(const SongEvent *event) {
    register SongPlayer *player __asm__("$5");
    __asm__ volatile("move %0, $17" : "=r"(player));
    run_message(player, event);
}

/* --- Events ------------------------------------------------------------- */

static void run_track(SongPlayer *player) {
    SongEvent event;
    if (player->track == 0) return;
    event.type = 0;     /* the original leaves it unset; see read_track_event */
    read_track_event(player->track, &event);
    switch (event.type) {
    case TRACK_MIDI:
        run_message(player, &event);
        post_next_track_event(player);
        break;
    case TRACK_TEMPO:
        apply_tempo_event(&event, player);
        post_next_track_event(player);
        break;
    case TRACK_END:
        player->state = SONG_ENDING;
        event.type = SONG_ENDED;
        post_event(&player->queue, &event, AFTER_ALL);
        break;
    }
}

static void change_volume(SongPlayer *player) {
    Voice *const voice = player->event.data.note.voice;
    Note *const note = voice->note;
    const s32 time = player->event.data.note.time;
    if (note->phase == PHASE_ATTACK) note->phase = PHASE_DECAY;
    note->envelope_volume = player->event.data.note.volume;
    note->envelope_end = player->time + time;
    fade_voice_volume(player->mixer, voice, note_volume(note, player), time);
}

static void change_tremolo(SongPlayer *player) {
    Note *const note = player->event.data.wobble.note;
    SongEvent next;
    f32 value;
    s32 time;
    next.data.wobble.wobble = player->event.data.wobble.wobble;
    time = player->change_wobble(next.data.wobble.wobble, &value);
    note->tremolo = (u8)to_unsigned(value);
    send_volume(player, note);
    next.type = SONG_TREMOLO;
    next.data.wobble.note = note;
    post_event(&player->queue, &next, time);
}

static void change_vibrato(SongPlayer *player) {
    Note *const note = player->event.data.wobble.note;
    SongEvent next;
    s32 time;
    f32 value;
    next.data.wobble.channel = player->event.data.wobble.channel;
    next.data.wobble.wobble = player->event.data.wobble.wobble;
    time = player->change_wobble(next.data.wobble.wobble, &value);
    note->vibrato = value;
    set_voice_pitch(player->mixer, &note->voice, pitch_of(player, note, next.data.wobble.channel));
    next.type = SONG_VIBRATO;
    next.data.wobble.note = note;
    post_event(&player->queue, &next, time);
}

/* Nothing sounds any more: the song is over. */
static void end_song(SongPlayer *player) {
    if (player->state != SONG_ENDING) return;
    while (player->first_note != 0) end_note(player, &player->first_note->voice);
    player->time = 0;
    player->state = SONG_STOPPED;
}

static void fade_out_song(SongPlayer *player) {
    SongEvent ended;
    Note *note;
    if (player->state != SONG_PLAYING) return;
    drop_events_of_type(&player->queue, SONG_TRACK);
    drop_events_of_type(&player->queue, SONG_MIDI);
    for (note = player->first_note; note != 0; note = note->next)
        if (check_note_end(player, &note->voice, STOP_TIME)) release_note(player, &note->voice, STOP_TIME);
    player->state = SONG_ENDING;
    ended.type = SONG_ENDED;
    post_event(&player->queue, &ended, AFTER_ALL);
}

static void run_event(SongPlayer *player) {
    const SongEvent *const event = &player->event;
    Note *note;
    switch (event->type) {
    case SONG_TRACK:
        run_track(player);
        break;
    case SONG_MIDI:
        run_message(player, event);
        break;
    case SONG_NOTE_END:
        end_note(player, event->data.note.voice);
        break;
    case SONG_ENVELOPE:
        change_volume(player);
        break;
    case SONG_TEMPO:
        apply_tempo_event(event, player);
        break;
    case SONG_IDLE: {
        SongEvent idle;
        idle.type = SONG_IDLE;
        post_event(&player->queue, &idle, player->idle_time);
        break;
    }
    case SONG_VOLUME:
        player->volume = event->data.volume;
        for (note = player->first_note; note != 0; note = note->next) send_volume(player, note);
        break;
    case SONG_LOOP:
        player->loop_start = event->data.loop.start;
        player->loop_end = event->data.loop.end;
        player->loop_count = event->data.loop.count;
        break;
    case SONG_PRIORITY:
        player->channels[event->data.priority.channel].priority = event->data.priority.priority;
        break;
    case SONG_SET_TRACK:
        player->track = event->data.track;
        player->tick_time = player->track != 0 ? (s32)(DEFAULT_BEAT_TIME * player->track->beat_per_tick)
                                               : DEFAULT_TICK_TIME;
        if (player->bank != 0) set_up_channels_for_bank(player, player->bank);
        break;
    case SONG_SET_BANK:
        player->bank = event->data.bank;
        set_up_channels_for_bank(player, player->bank);
        break;
    case SONG_PLAY:
        if (player->state == SONG_PLAYING) break;
        player->state = SONG_PLAYING;
        post_next_track_event(player);
        break;
    case SONG_ENDED:
        end_song(player);
        break;
    case SONG_STOP:
        fade_out_song(player);
        break;
    case SONG_TREMOLO:
        change_tremolo(player);
        break;
    case SONG_VIBRATO:
        change_vibrato(player);
        break;
    }
}

/* Runs the events that are due and returns the time until the next one. The
 * idle event always comes back, so the queue is never empty. */
__attribute__((noinline, section(".recomp_patch")))
s32 run_song_player(SongPlayer *player) {
    do {
        run_event(player);
        player->wait = take_next_event(&player->queue, &player->event);
    } while (player->wait == 0);
    player->time += player->wait;
    return player->wait;
}

/* The player's first event is the idle one. */
__attribute__((noinline, section(".recomp_patch")))
void set_up_song_player(SongPlayer *player, const PlayerSetup *setup) {
    const u32 pool = setup->pool;
    Note *notes;
    s32 i;
    player->bank = 0;
    player->track = 0;
    player->unknown_30 = 255;
    player->tick_time = DEFAULT_TICK_TIME;
    player->wait = 0;
    player->state = SONG_STOPPED;
    player->volume = 0x7fff;
    player->mixer = mixer_address;
    player->idle_time = IDLE_TIME;
    player->time = 0;
    player->unknown_35 = setup->unknown_09;
    player->start_wobble = setup->start_wobble;
    player->change_wobble = setup->change_wobble;
    player->end_wobble = setup->end_wobble;
    player->loop_start = 0;
    player->loop_end = 0;
    player->loop_count = 0;
    player->event.type = SONG_IDLE;
    player->channel_count = setup->channel_count;
    player->channels = (Channel *)pool_allocate(0, 0, pool, setup->channel_count, sizeof(Channel));
    reset_channels(player);
    notes = (Note *)pool_allocate(0, 0, pool, setup->note_count, sizeof(Note));
    player->free_notes = 0;
    for (i = 0; i < setup->note_count; ++i) {
        notes[i].next = player->free_notes;
        player->free_notes = &notes[i];
    }
    player->first_note = 0;
    player->last_note = 0;
    set_up_event_queue(&player->queue, pool_allocate(0, 0, pool, setup->event_count, sizeof(QueuedEvent)),
                  setup->event_count);
    player->next_player = 0;
    player->due_now = PLAYER_ENTRY;
    player->self = player;
    add_player_to_mixer(mixer_address, player);
}

/* --- The game's calls. Each posts an event for the player's next turn. ---- */

__attribute__((noinline, section(".recomp_patch")))
void set_song_loop(SongPlayer *player, const Marker *start, const Marker *end, s32 count) {
    SongEvent event;
    event.type = SONG_LOOP;
    event.data.loop.start = start;
    event.data.loop.end = end;
    event.data.loop.count = count;
    post_event(&player->queue, &event, 0);
}

__attribute__((noinline, section(".recomp_patch")))
void set_song_track(SongPlayer *player, Track *track) {
    SongEvent event;
    event.type = SONG_SET_TRACK;
    event.data.track = track;
    post_event(&player->queue, &event, 0);
}

__attribute__((noinline, section(".recomp_patch")))
void set_song_bank(SongPlayer *player, Bank *bank) {
    SongEvent event;
    event.type = SONG_SET_BANK;
    event.data.bank = bank;
    post_event(&player->queue, &event, 0);
}

__attribute__((noinline, section(".recomp_patch")))
void set_song_volume(SongPlayer *player, s32 volume) {
    SongEvent event;
    event.type = SONG_VOLUME;
    event.data.volume = (s16)volume;
    post_event(&player->queue, &event, 0);
}

__attribute__((noinline, section(".recomp_patch")))
void play_song(SongPlayer *player) {
    SongEvent event;
    event.type = SONG_PLAY;
    post_event(&player->queue, &event, 0);
}

__attribute__((noinline, section(".recomp_patch")))
void stop_song(SongPlayer *player) {
    SongEvent event;
    event.type = SONG_STOP;
    post_event(&player->queue, &event, 0);
}
