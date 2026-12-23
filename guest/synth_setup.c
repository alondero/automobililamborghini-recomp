#include "race_world.h"

/* Recovered USA audio synthesizer, assembly: runtime 0x80079270..0x80079570
 * and 0x80080520..0x800805B8. It takes memory from the audio pool, joins the
 * stages of every channel and connects them to the mixers, the echo and the
 * output. The stages are in synth_voices.c, synth_envelope.c and
 * synth_effects.c. Evidence: docs/audio-code-source.md. */

#define SYNTH __attribute__((noinline, section(".recomp_patch")))

typedef struct Link {
    struct Link *next, *previous;
} Link;

/* The parts are opaque here; only their sizes matter. */
typedef struct { u32 words[7]; } Output;
typedef struct { u32 words[8]; } Mixer;
typedef struct { u32 words[11]; } Effect;
typedef struct { u32 words[18]; } Reader;
typedef struct { u32 words[13]; } Resampler;
typedef struct { u32 words[19]; } Envelope;

/* One voice of the microcode: the chain reader, resampler, envelope. */
typedef struct {
    Link link;
    void *user;                     /* 0x08 */
    Envelope *stage;                /* 0x0c: where changes go in */
    Reader reader;                  /* 0x10 */
    Resampler resampler;            /* 0x58 */
    Envelope envelope;              /* 0x8c */
    s32 delay;                      /* 0xd8 */
} Channel;
_Static_assert(sizeof(Channel) == 0xdc, "Channel stride");
_Static_assert(__builtin_offsetof(Channel, resampler) == 0x58, "Channel resampler");
_Static_assert(__builtin_offsetof(Channel, envelope) == 0x8c, "Channel envelope");

/* The voices of a bus are mixed first, then its effect runs. */
typedef struct {
    Mixer mixer;
    Effect effect;
} Bus;
_Static_assert(sizeof(Bus) == 0x4c, "Bus stride");

typedef struct {
    struct Update *next;
    u8 unknown_04[0x18];
} FreeUpdate;
_Static_assert(sizeof(FreeUpdate) == 28, "Update stride");

typedef struct {
    s32 unknown_00;
    s32 channels;
    s32 updates;
    s32 unknown_0c;
    void *new_fetch;                /* 0x10: gives a reader its source of samples */
    void *pool;                     /* 0x14 */
    s32 sample_rate;                /* 0x18 */
    u8 effect;                      /* 0x1c: 0 for none */
} Settings;

typedef struct {
    void *players;
    Link free_channels;             /* 0x04 */
    Link used_channels;             /* 0x0c */
    Link ended_channels;            /* 0x14 */
    s32 update_time;                /* 0x1c */
    s32 time;                       /* 0x20 */
    void *new_fetch;                /* 0x24 */
    void *pool;                     /* 0x28 */
    void *free_updates;             /* 0x2c */
    Mixer *echo_mixer;              /* 0x30 */
    Bus *buses;                     /* 0x34 */
    Output *output;                 /* 0x38 */
    s32 channel_count, bus_count;   /* 0x3c */
    s32 sample_rate;                /* 0x44 */
    s32 block_limit;                /* 0x48: samples */
} Synthesizer;
_Static_assert(sizeof(Synthesizer) == 0x4c, "Synthesizer size");
#define BLOCK_LIMIT 160

enum { SET_SOURCE = 1, ADD_SOURCE = 2 };

void *pool_allocate(s32 unused_0, s32 unused_1, void *pool, s32 count, s32 item_size);  /* memory from a pool */
void func_800798C0(Link *item, Link *after);        /* puts it into a list */
void func_80080980(Output *output);                 /* new stages */
void func_800809C4(Mixer *echo_mixer, void **sources, s32 limit);
void func_80080A18(Mixer *voice_mixer, void **sources, s32 limit);
void func_80080A6C(Resampler *resampler, void *pool);
void func_80080AF4(Reader *reader, void *new_fetch, void *pool);
void func_80080B9C(Envelope *envelope, void *pool);
void func_80080CE0(Effect *effect, const Settings *settings, void *pool);
s32 func_800811C0(Mixer *echo_mixer, s32 parameter, void *value);   /* their settings */
void func_80081310(Reader *reader, s32 parameter, void *value);
s32 func_80081E60(Resampler *resampler, s32 parameter, void *value);
s32 func_80082274(Envelope *envelope, s32 parameter, void *value);
s32 func_80082DC0(Mixer *voice_mixer, s32 parameter, void *value);
s32 func_80082ED0(Output *output, s32 parameter, void *value);
s32 func_80087324(Effect *effect, s32 parameter, void *value);

static void *allocate(void *pool, s32 count, s32 item_size) {
    return pool_allocate(0, 0, pool, count, item_size);
}

/* Puts an effect after the voices of a bus and sends its result on. */
SYNTH Effect *func_80081120(Synthesizer *synthesizer, s32 bus, const Settings *settings, void *pool) {
    bus = (s16)bus;
    func_80080CE0(&synthesizer->buses[bus].effect, settings, pool);
    func_80087324(&synthesizer->buses[bus].effect, SET_SOURCE, &synthesizer->buses[bus].mixer);
    func_800811C0(synthesizer->echo_mixer, ADD_SOURCE, &synthesizer->buses[bus].effect);
    return &synthesizer->buses[bus].effect;
}

static void new_channel(Synthesizer *synthesizer, Channel *channel, void *pool) {
    func_800798C0(&channel->link, &synthesizer->free_channels);
    channel->user = 0;
    func_80080AF4(&channel->reader, synthesizer->new_fetch, pool);
    func_80081310(&channel->reader, SET_SOURCE, 0);
    func_80080A6C(&channel->resampler, pool);
    func_80081E60(&channel->resampler, SET_SOURCE, &channel->reader);
    func_80080B9C(&channel->envelope, pool);
    func_80082274(&channel->envelope, SET_SOURCE, &channel->resampler);
    func_80082DC0(&synthesizer->buses[0].mixer, ADD_SOURCE, &channel->envelope);
    channel->stage = &channel->envelope;
}

SYNTH void func_80079E70(Synthesizer *synthesizer, const Settings *settings) {
    void *pool = settings->pool;
    synthesizer->players = 0;
    synthesizer->channel_count = settings->channels;
    synthesizer->time = 0;
    synthesizer->update_time = 0;
    synthesizer->sample_rate = settings->sample_rate;
    synthesizer->block_limit = BLOCK_LIMIT;
    synthesizer->new_fetch = settings->new_fetch;

    Output *output = allocate(pool, 1, sizeof(Output));
    func_80080980(output);
    synthesizer->output = output;

    synthesizer->buses = allocate(pool, 1, sizeof(Bus));
    synthesizer->bus_count = 1;
    func_80080A18(&synthesizer->buses[0].mixer, allocate(pool, settings->channels, sizeof(void *)), settings->channels);
    synthesizer->echo_mixer = allocate(pool, 1, sizeof(Mixer));
    func_800809C4(synthesizer->echo_mixer, allocate(pool, settings->channels, sizeof(void *)), settings->channels);
    if (settings->effect) func_80081120(synthesizer, 0, settings, pool);
    else func_800811C0(synthesizer->echo_mixer, ADD_SOURCE, &synthesizer->buses[0].mixer);

    synthesizer->free_channels = (Link){ 0, 0 };
    synthesizer->ended_channels = (Link){ 0, 0 };
    synthesizer->used_channels = (Link){ 0, 0 };
    Channel *channels = allocate(pool, settings->channels, sizeof(Channel));
    for (s32 i = 0; i < settings->channels; ++i) new_channel(synthesizer, &channels[i], pool);
    func_80082ED0(output, SET_SOURCE, synthesizer->echo_mixer);

    FreeUpdate *updates = allocate(pool, settings->updates, sizeof(FreeUpdate));
    synthesizer->free_updates = 0;
    for (s32 i = 0; i < settings->updates; ++i) {
        updates[i].next = synthesizer->free_updates;
        synthesizer->free_updates = &updates[i];
    }
    synthesizer->pool = pool;
}
