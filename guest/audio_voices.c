#include "race_world.h"

/* Recovered USA audio library, voices: runtime 0x8007F440..0x8007FA90 and
 * 0x8007FB30..0x8007FC80. A player's voice borrows one of the few voices of
 * the audio microcode. Every change is an update record with the sample at
 * which it takes effect. Evidence: docs/audio-code-source.md. */

typedef struct Link {
    struct Link *next, *previous;
} Link;

/* A change of one voice. The use of the last fields depends on the type. */
typedef struct Update {
    struct Update *next;
    s32 time;                   /* sample */
    s16 type;
    s16 fixed_pitch;            /* the voice never resamples */
    union { s32 number; f32 ratio; u32 address; } value;    /* 0x0c */
    union {
        s32 samples;                                        /* 0x10: length of a volume change */
        struct { s16 volume; u8 pan, echo; } start;
    } more;
    s32 start_samples;          /* 0x14 */
    u32 wave;                   /* 0x18 */
} Update;
_Static_assert(sizeof(Update) == 28, "Update size");

enum {
    UPDATE_RELEASE = 0, UPDATE_PITCH = 7, UPDATE_VOLUME = 11, UPDATE_PAN = 12,
    UPDATE_START = 13, UPDATE_WAVE = 14, UPDATE_STOP = 15, UPDATE_ECHO = 16,
};

typedef struct Stage Stage;
struct Stage {
    u8 unknown_00[8];
    s32 (*set)(Stage *stage, s32 parameter, Update *update);
};
#define SET_UPDATE 3

typedef struct Voice Voice;
/* A voice of the microcode. */
typedef struct {
    Link link;
    Voice *user;                /* 0x08 */
    Stage *stage;               /* 0x0c: first stage of its sound chain */
    u8 unknown_10[0xc8];
    s32 delay;                  /* 0xd8: samples until the new user begins */
} Channel;
_Static_assert(__builtin_offsetof(Channel, delay) == 0xd8, "Channel delay");

/* A voice of a player. */
struct Voice {
    Link unknown_00;
    Channel *channel;           /* 0x08: 0 while it has none */
    u32 unknown_0c;
    u32 owner;                  /* 0x10 */
    s16 unknown_14;
    s16 priority;
    s16 unknown_18;             /* copied from the setup, never read here */
    s16 fixed_pitch;
};
_Static_assert(sizeof(Voice) == 28, "Voice size");

typedef struct {
    s16 priority;
    s16 unknown_02;
    u8 fixed_pitch;
} VoiceSetup;

typedef struct {
    u32 players;
    Link free_voices;           /* 0x04 */
    Link used_voices;           /* 0x0c */
    Link ended_voices;          /* 0x14 */
    s32 update_time;            /* 0x1c */
} Mixer;

#define FADE_SAMPLES 512        /* a taken voice first fades out */
#define FADE_MARGIN 64

void unlink_list_item(Link *item);                         /* takes it out of its list */
void link_list_item_after(Link *item, Link *after);
Update *take_update_record(void);                            /* a free record, or 0 */
s32 microseconds_to_samples(const Mixer *mixer, s32 microseconds);    /* in samples */
void retire_voice(Mixer *mixer, Channel *channel);     /* ends its use */

/* Finds a voice of the microcode: one that has just ended, a free one, or the
 * least important one in use if it matters no more than the new sound. Returns
 * 1 when the voice was in use. Among equals the last of the list is taken. */
__attribute__((noinline, section(".recomp_patch")))
s32 find_microcode_voice(Mixer *mixer, Channel **found, s32 new_priority) {
    s16 priority = (s16)new_priority;
    s32 taken = 0;
    Link *item = mixer->ended_voices.next;
    if (item == 0) item = mixer->free_voices.next;
    if (item != 0) {
        *found = (Channel *)item;
        unlink_list_item(item);
        link_list_item_after(item, &mixer->used_voices);
        return 0;
    }
    for (item = mixer->used_voices.next; item != 0; item = item->next) {
        Channel *const channel = (Channel *)item;
        if (priority < channel->user->priority || channel->delay != 0) continue;
        *found = channel;
        taken = 1;
        priority = channel->user->priority;
    }
    return taken;
}

static void send(Channel *channel, Update *update) {
    channel->stage->set(channel->stage, SET_UPDATE, update);
}

/* Gives a player's voice a voice of the microcode; 0 when there is none. A
 * voice taken from another sound fades out first. The original does not check
 * for a record here, and would write to address 0 if all were in use. */
__attribute__((noinline, section(".recomp_patch")))
s32 borrow_microcode_voice(Mixer *mixer, Voice *voice, const VoiceSetup *setup) {
    Channel *channel = 0;
    Update *update;
    s32 taken;
    voice->priority = setup->priority;
    voice->fixed_pitch = setup->fixed_pitch;
    voice->unknown_0c = 0;
    voice->unknown_18 = setup->unknown_02;
    voice->unknown_14 = 0;
    voice->channel = 0;
    taken = find_microcode_voice(mixer, &channel, setup->priority);
    if (channel == 0) return 0;
    if (taken) {
        channel->delay = FADE_SAMPLES;
        channel->user->channel = 0;
        update = take_update_record();
        update->type = UPDATE_VOLUME;
        update->time = mixer->update_time;
        update->value.number = 0;
        update->more.samples = channel->delay - FADE_MARGIN;
        send(channel, update);
        update = take_update_record();
        if (update != 0) {
            update->type = UPDATE_STOP;
            update->next = 0;
            update->time = mixer->update_time + channel->delay;
            send(channel, update);
        }
    } else {
        channel->delay = 0;
    }
    channel->user = voice;
    voice->channel = channel;
    return 1;
}

/* A record for a change of this voice now, or 0 when the voice has lost its
 * microcode voice or every record is in use. The change is then dropped. */
static Update *new_update(const Mixer *mixer, const Voice *voice, s32 type) {
    Update *update;
    if (voice->channel == 0) return 0;
    update = take_update_record();
    if (update == 0) return 0;
    update->next = 0;
    update->time = mixer->update_time + voice->channel->delay;
    update->type = (s16)type;
    return update;
}

__attribute__((noinline, section(".recomp_patch")))
void set_voice_wave(Mixer *mixer, Voice *voice, u32 wave) {
    Update *const update = new_update(mixer, voice, UPDATE_WAVE);
    if (update == 0) return;
    update->value.address = wave;
    update->fixed_pitch = voice->fixed_pitch;
    send(voice->channel, update);
}

__attribute__((noinline, section(".recomp_patch")))
void set_voice_pan(Mixer *mixer, Voice *voice, s32 pan) {
    Update *const update = new_update(mixer, voice, UPDATE_PAN);
    if (update == 0) return;
    update->value.number = (u8)pan;
    send(voice->channel, update);
}

/* Moves the volume to a new value within the given time. */
__attribute__((noinline, section(".recomp_patch")))
void fade_voice_volume(Mixer *mixer, Voice *voice, s32 volume, s32 microseconds) {
    Update *const update = new_update(mixer, voice, UPDATE_VOLUME);
    if (update == 0) return;
    update->value.number = (s16)volume;
    update->more.samples = microseconds_to_samples(mixer, microseconds);
    send(voice->channel, update);
}

__attribute__((noinline, section(".recomp_patch")))
void set_voice_pitch(Mixer *mixer, Voice *voice, f32 ratio) {
    Update *const update = new_update(mixer, voice, UPDATE_PITCH);
    if (update == 0) return;
    update->value.ratio = ratio;
    send(voice->channel, update);
}

__attribute__((noinline, section(".recomp_patch")))
void set_voice_echo(Mixer *mixer, Voice *voice, s32 echo) {
    Update *const update = new_update(mixer, voice, UPDATE_ECHO);
    if (update == 0) return;
    update->value.number = (u8)echo;
    send(voice->channel, update);
}

__attribute__((noinline, section(".recomp_patch")))
void stop_voice(Mixer *mixer, Voice *voice) {
    Update *const update = new_update(mixer, voice, UPDATE_STOP);
    if (update == 0) return;
    send(voice->channel, update);
}

/* Gives the microcode voice back. A voice that still waits for its start is
 * given back by an update; without a free record it stays with the player. */
__attribute__((noinline, section(".recomp_patch")))
void return_microcode_voice(Mixer *mixer, Voice *voice) {
    if (voice->channel == 0) return;
    if (voice->channel->delay != 0) {
        Update *const update = new_update(mixer, voice, UPDATE_RELEASE);
        if (update == 0) return;
        update->value.address = (u32)voice->channel;
        send(voice->channel, update);
    } else {
        retire_voice(mixer, voice->channel);
    }
    voice->channel = 0;
}

#define CENT_UP F32_AT(0x8008f110u)         /* 1.000578, the 1200th root of 2 */
#define CENT_DOWN F32_AT(0x8008f114u)       /* 0.999423, one divided by it */

/* Hundredths of a semitone to a pitch ratio, by repeated squaring. */
__attribute__((noinline, section(".recomp_patch")))
f32 cents_to_pitch_ratio(s32 cents) {
    f32 ratio = 1.0f, power = CENT_UP;
    if (cents < 0) {
        cents = -cents;
        power = CENT_DOWN;
    }
    for (; cents != 0; cents >>= 1) {
        if ((cents & 1) != 0) ratio *= power;
        power *= power;
    }
    return ratio;
}

/* Starts a voice with all its values in one update. */
__attribute__((noinline, section(".recomp_patch")))
void start_voice(Mixer *mixer, Voice *voice, u32 wave, f32 ratio, s32 volume, s32 pan, s32 echo,
                   s32 microseconds) {
    Update *const update = new_update(mixer, voice, UPDATE_START);
    if (update == 0) return;
    update->fixed_pitch = voice->fixed_pitch;
    update->more.start.pan = (u8)pan;
    update->more.start.echo = (u8)echo;
    update->more.start.volume = (s16)volume;
    update->value.ratio = ratio;
    update->start_samples = microseconds_to_samples(mixer, microseconds);
    update->wave = wave;
    send(voice->channel, update);
}

__attribute__((noinline, section(".recomp_patch")))
void set_voice_priority(Mixer *mixer, Voice *voice, s32 priority) {
    (void)mixer;
    voice->priority = (s16)priority;
}
