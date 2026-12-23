/* Recovered USA audio library calls the host replaces: runtime 0x8007F3F0 and
 * 0x80078B20. Reference only, never linked into the game: the port runs its
 * own versions, which also give other threads a turn. Evidence:
 * docs/system-library-source.md. */
typedef signed int s32;
typedef unsigned int u32;

/* The part of an effect or song player that the mixer knows. */
typedef struct Player {
    struct Player *next;
    u32 unknown_04[3];
    s32 due;                    /* 0x10: sample of its next turn */
} Player;

typedef struct {
    Player *players;
    u32 unknown_04[7];
    s32 time;                   /* 0x20: samples made so far */
} Mixer;

typedef struct {
    u32 unknown_00[11];
    s32 state;                  /* 0x2c: 0 stopped, 1 playing, 2 ending */
} SongPlayer;

u32 osSetIntMask(u32 mask);
#define INTERRUPTS_OFF 1u

/* Adds a player to the mixer, due at once. */
void func_8007FFF0(Mixer *mixer, Player *player) {
    const u32 mask = osSetIntMask(INTERRUPTS_OFF);
    player->due = mixer->time;
    player->next = mixer->players;
    mixer->players = player;
    osSetIntMask(mask);
}

s32 func_80079720(const SongPlayer *player) {
    return player->state;
}
