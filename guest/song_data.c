#include "race_world.h"

/* Recovered USA audio library, song and instrument data: runtime
 * 0x80076430..0x8007651C, 0x80076628..0x80076668 and 0x800783A0..0x800789C0.
 * It turns the offsets in loaded files into addresses and reads the one track
 * of a standard MIDI file. Evidence: docs/audio-code-source.md. */

/* The parts of an instrument in a bank file. Shared parts are marked once
 * their offsets are addresses. */
typedef struct {
    u32 samples;
    s32 length;
    u8 format, located;
    u32 loop;                   /* 0x0c: 0 when the wave does not loop */
    u32 code_book;              /* 0x10: packed waves only */
} Wave;
enum { WAVE_PACKED = 0, WAVE_PLAIN = 1 };

typedef struct {
    u32 envelope, key_range, wave;
    u8 pan, volume, located;
} Sound;

typedef struct {
    u8 volume, pan, priority, located;
    u8 unknown_04[8];           /* vibrato and tremolo, guest/song_player.c */
    s16 bend_range;
    s16 sound_count;
    u32 sounds[1];
} Instrument;

typedef struct {
    s16 unknown_00;
    s16 song_count;
    struct { u32 data; s32 length; } songs[1];
} SongFile;

typedef struct {
    u8 *data;
    u8 *first_event;
    u8 *cursor;                 /* 0x08 */
    u32 ticks;                  /* 0x0c: time of the last event read */
    u32 length;                 /* 0x10 */
    f32 beat_per_tick;          /* 0x14 */
    s16 ticks_per_beat;         /* 0x18 */
    s16 running_status;         /* 0x1a: status byte an event may leave out */
} Track;
_Static_assert(sizeof(Track) == 28, "Track size");

/* A place in a track. */
typedef struct {
    u8 *cursor;
    u32 ticks;                  /* of the last event before it */
    u32 next_ticks;             /* of the event at it */
    s16 running_status;
} Marker;

enum { EVENT_MIDI = 1, EVENT_TEMPO = 3, EVENT_END = 4 };
typedef struct {
    s16 type;
    u32 ticks;                  /* since the event before it */
    u8 bytes[6];
} TrackEvent;

#define META 0xff
#define META_TEMPO 0x51
#define META_END 0x2f
#define STATUS_BIT 0x80
#define PROGRAM_CHANGE 0xc0
#define CHANNEL_PRESSURE 0xd0
#define FILE_MAGIC 0x4d546864u      /* "MThd" */
#define TRACK_MAGIC 0x4d54726bu     /* "MTrk" */

u32 read_midi_number(Track *track);    /* reads a number of any length */
u32 read_midi_u32(Track *track);    /* reads 32 bits */
s32 read_midi_s16(Track *track);    /* reads 16 bits */

/* The third argument is not used; the original leaves its register unset. */
__attribute__((noinline, section(".recomp_patch")))
void relocate_instrument(Instrument *instrument, u32 file, u32 unused, u32 sample_data) {
    s32 i;
    (void)unused;
    if (instrument->located) return;
    instrument->located = 1;
    for (i = 0; i < instrument->sound_count; ++i) {
        Sound *sound;
        Wave *wave;
        instrument->sounds[i] += file;
        sound = (Sound *)instrument->sounds[i];
        if (sound->located) continue;
        sound->located = 1;
        sound->envelope += file;
        sound->key_range += file;
        sound->wave += file;
        wave = (Wave *)sound->wave;
        if (wave->located) continue;
        wave->located = 1;
        wave->samples += sample_data;
        if (wave->format == WAVE_PACKED) {
            wave->code_book += file;
            if (wave->loop != 0) wave->loop += file;
        } else if (wave->format == WAVE_PLAIN) {
            if (wave->loop != 0) wave->loop += file;
        }
    }
}

__attribute__((noinline, section(".recomp_patch")))
void relocate_song_file(SongFile *file, u32 address) {
    s32 i;
    for (i = 0; i < file->song_count; ++i) file->songs[i].data += address;
}

__attribute__((noinline, section(".recomp_patch")))
void mark_track_place(const Track *track, Marker *marker) {
    marker->cursor = track->cursor;
    marker->running_status = track->running_status;
    marker->ticks = track->ticks;
}

__attribute__((noinline, section(".recomp_patch")))
void go_to_track_place(Track *track, const Marker *marker) {
    track->cursor = marker->cursor;
    track->running_status = marker->running_status;
    track->ticks = marker->ticks;
}

__attribute__((noinline, section(".recomp_patch")))
u32 track_ticks(const Track *track) {
    return track->ticks;
}

/* Reads the next event. Of the meta events only the tempo and the end of the
 * track are known. Any other leaves the event as it was, and its length and
 * data would be read as the next events. */
__attribute__((noinline, section(".recomp_patch")))
void read_track_event(Track *track, TrackEvent *event) {
    const u32 ticks = read_midi_number(track);
    u32 status, kind, i;
    track->ticks += ticks;
    status = *track->cursor++;
    if (status == META) {
        const u32 meta = *track->cursor++;
        if (meta == META_TEMPO) {
            event->type = EVENT_TEMPO;
            event->ticks = ticks;
            event->bytes[0] = (u8)status;
            event->bytes[1] = (u8)meta;
            for (i = 2; i < 6; ++i) event->bytes[i] = *track->cursor++;     /* length, microseconds a beat */
        } else if (meta == META_END) {
            event->type = EVENT_END;
            event->ticks = ticks;
            event->bytes[0] = (u8)status;
            event->bytes[1] = (u8)meta;
            event->bytes[2] = *track->cursor++;
        }
        track->running_status = 0;
        return;
    }
    event->type = EVENT_MIDI;
    event->ticks = ticks;
    if ((status & STATUS_BIT) != 0) {
        event->bytes[0] = (u8)status;
        event->bytes[1] = *track->cursor++;
        track->running_status = (s16)status;
    } else {
        event->bytes[0] = (u8)track->running_status;
        event->bytes[1] = (u8)status;
    }
    kind = event->bytes[0] & 0xf0;
    event->bytes[2] = kind == PROGRAM_CHANGE || kind == CHANNEL_PRESSURE ? 0 : *track->cursor++;
}

/* Finds the first event at or after a time, or the last event of the track. */
__attribute__((noinline, section(".recomp_patch")))
void find_track_time(Track *track, Marker *marker, u32 ticks) {
    u8 *const old_cursor = track->cursor;
    const s16 old_status = track->running_status;
    const u32 old_ticks = track->ticks;
    Marker place;
    TrackEvent event;
    if (ticks == 0) {
        marker->cursor = track->first_event;
        marker->running_status = 0;
        marker->ticks = 0;
        marker->next_ticks = 0;
        return;
    }
    track->cursor = track->first_event;
    track->running_status = 0;
    track->ticks = 0;
    event.type = EVENT_MIDI;    /* the original leaves it unset, which an unknown first event would show */
    do {
        mark_track_place(track, &place);
        read_track_event(track, &event);
        if (event.type == EVENT_END) {
            mark_track_place(track, &place);
            break;
        }
    } while (track->ticks < ticks);
    marker->cursor = place.cursor;
    marker->running_status = place.running_status;
    marker->ticks = place.ticks;
    marker->next_ticks = track->ticks;
    track->cursor = old_cursor;
    track->running_status = old_status;
    track->ticks = old_ticks;
}

/* The console's conversion to an unsigned number: below zero and from 2^32 on
 * it gives all ones. */
static u32 as_unsigned(f64 value) {
    if (value > -1.0 && value < 2147483648.0) return (u32)(s32)value;
    if (value >= 2147483648.0 && value < 4294967296.0) return (u32)(s32)(value - 2147483648.0) | 0x80000000u;
    return 0xffffffffu;
}

/* Seconds to ticks at a tempo in microseconds a beat. */
__attribute__((noinline, section(".recomp_patch")))
u32 seconds_to_ticks(const Track *track, f32 seconds, u32 tempo) {
    return as_unsigned((f64)seconds * 1000000.0 * (f64)track->ticks_per_beat / (f64)tempo);
}

/* Ticks to seconds. */
__attribute__((noinline, section(".recomp_patch")))
f32 ticks_to_seconds(const Track *track, s32 ticks, u32 tempo) {
    f32 beat = (f32)(s32)tempo;
    if ((s32)tempo < 0) beat += 4294967296.0f;
    return (f32)((f64)((f32)ticks * beat) / ((f64)(f32)track->ticks_per_beat * 1000000.0));
}

/* Tells how many ticks pass before the next event without reading it. Returns
 * 0 at the end of the data. */
__attribute__((noinline, section(".recomp_patch")))
s32 ticks_to_next_event(Track *track, u32 *ticks) {
    u8 *const cursor = track->cursor;
    if ((u32)cursor >= (u32)track->data + track->length) return 0;
    *ticks = read_midi_number(track);
    track->cursor = cursor;
    return 1;
}

/* Opens a MIDI file of format 0 with one track. On any other file it stops
 * early and leaves `first_event` as it was. */
__attribute__((noinline, section(".recomp_patch")))
void open_midi_track(Track *track, u8 *data, u32 length) {
    track->data = data;
    track->length = length;
    track->running_status = 0;
    track->ticks = 0;
    track->cursor = data;
    if (read_midi_u32(track) != FILE_MAGIC) return;
    read_midi_u32(track);                               /* length of the header */
    if (read_midi_s16(track) != 0) return;              /* format */
    if (read_midi_s16(track) != 1) return;              /* tracks */
    track->ticks_per_beat = (s16)read_midi_s16(track);
    if ((track->ticks_per_beat & 0x8000) != 0) return;  /* time code, not beats */
    track->beat_per_tick = (f32)(1.0 / (f64)(f32)track->ticks_per_beat);
    if (read_midi_u32(track) != TRACK_MAGIC) return;
    read_midi_u32(track);                               /* length of the track */
    track->first_event = track->cursor;
}
