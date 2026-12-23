#include "records.h"

/* Recovered USA race times: their sums, their text, the best-five tables of
 * single races, and two results panels.
 *   func_80040868  runtime 0x8003FC68  enters a race time in the best five
 *   func_80041C14  runtime 0x80041014  places of one player, split-screen results
 *   func_80041E04  runtime 0x80041204  victory code
 *   func_8005464C  runtime 0x80053A4C  a time as text
 *   func_8005482C  runtime 0x80053C2C  sum of the laps of a race
 *   func_80054BCC  runtime 0x80053FCC  sum of the rounds of a championship
 * All run on the game thread. Evidence: docs/menu-code-source.md. */

#define ENTRY __attribute__((noinline, section(".recomp_patch")))

enum { HOURS, MINUTES, SECONDS, TICKS };        /* fields of a RaceTime */
#define SIXTY 60

/* Results, by player from 0. */
#define race_time(player) (&((RaceTime *)0x80098cb0u)[player])
#define total_time(player) (&((RaceTime *)0x80098e60u)[player])
#define lap_time(player, lap) \
    ((const RaceTime *)(0x800988e8u + (u32)((s32)(player) * 0xf0 + (s32)(lap) * 8)))
#define round_time(player, round) \
    ((const RaceTime *)(0x80098cd8u + (u32)((s32)(player) * 0x60 + (s32)(round) * 8)))
#define place_counts(player) S16S(0x80098ed0u + (u32)((s32)(player) * 8))

/* Best races, by table and difficulty: circuits 0 to 4, circuit 5, and
 * championships (guest/best_races.c). */
#define PLACES 5
#define LAST_CIRCUIT 5
typedef struct {
    RaceTime time[PLACES];
    u8 name[PLACES][NAME_STRIDE];
} BestRaces;
_Static_assert(sizeof(BestRaces) == 0x6e, "BestRaces stride");
#define best_races ((BestRaces (*)[2])0x800a4382u)

#define text_buffer ((u8 *)0x801797e0u)
#define no_time_text ((const u8 *)0x80089b30u)  /* --'--"-- */
#define place_words ((const u32 *)0x8013e794u)  /* 1ST to 4TH, with dots */

void func_8004D468(u32 text, s32 x, s32 y, s32 centered);       /* small font */
void func_8004DB08(s32 value, s32 digits, s32 trim);            /* into text_buffer */

/* Enters one player's total time in the best five. Returns the place from 0,
 * or -1 when the time is not good enough or the player did not finish. */
ENTRY s32 func_80040868(s32 player_argument) {
    const s16 player = (s16)player_argument;
    const RaceTime *const total = total_time(player);
    if (total->field[MINUTES] >= SIXTY || total->field[MINUTES] < 0) return -1;
    scratch_word = ticks(total);

    BestRaces *const best = &best_races[race_circuit >= LAST_CIRCUIT][race_difficulty != 0];
    counter = 0;
    do {
        if (scratch_word < ticks(&best->time[counter])) break;
        ++counter;
    } while (counter < PLACES);
    if (counter >= PLACES) return -1;

    row = PLACES - 2;
    D_800986F8 = PLACES - 1;
    while (row >= counter) {
        D_80098730 = 0;
        do {
            best->name[D_800986F8][D_80098730] = best->name[row][D_80098730];
            ++D_80098730;
        } while (D_80098730 < NAME_STRIDE);
        best->time[D_800986F8] = best->time[row];
        --D_800986F8;
        --row;
    }
    best->time[counter] = *total;
    row = 0;
    do {
        best->name[counter][row] = player_letter(player, row);
        ++row;
    } while (row < NAME_LETTERS);
    records_changed = 1;
    return counter;
}

/* The player's name, and how often they took each of the four places. */
ENTRY void func_80041C14(s32 player_argument, s32 x_argument, s32 y_argument) {
    const s16 player = (s16)player_argument, x = (s16)x_argument, y = (s16)y_argument;
    func_8004D468((u32)&player_letter(player, 0), x, y, 1);
    for (s32 place = 0; place < 4; ++place)
        func_8004D468(place_words[place], x - 46, y + 12 + 11 * place, 0);
    for (s32 place = 0; place < 4; ++place) {
        func_8004DB08(place_counts(player)[place], 3, 1);
        func_8004D468((u32)text_buffer, x + 42, y + 12 + 11 * place, 1);
    }
}

static s32 bits_set(s32 value) {
    s32 count = 0;
    for (s32 bit = 0; bit < 6; ++bit) count += (value >> bit) & 1;
    return count;
}

/* Draws the victory code: four numbers of three digits made from the total
 * time. Each depends on the scrambled time and on how often each decimal digit
 * occurs in it, so a wrong code is easy to tell. */
ENTRY void func_80041E04(s32 minutes, s32 seconds, s32 fraction, s32 x_argument, s32 y_argument) {
    const s16 x = (s16)x_argument, y = (s16)y_argument;
    const s32 a = 63 - (minutes & 63);
    const s32 b = (seconds & 63) ^ 63;
    const s32 c = (fraction & 7) << 3 | (fraction & 0x38) >> 3;
    s16 digit[10], number[4];
    for (s32 i = 0; i < 10; ++i) digit[i] = 0;
    ++digit[a / 10];
    ++digit[a % 10];
    ++digit[b / 10];
    ++digit[b % 10];
    ++digit[c / 10];
    ++digit[c % 10];

    number[0] = (s16)(((c | b | a) << 2) + a + b + c);
    number[1] = (s16)((digit[4] << 6) + (digit[9] << 3) + digit[2] + c + 143);
    number[2] = (s16)((digit[3] << 6) + (digit[1] << 3) + digit[8] + b + 217);
    number[3] = (s16)((digit[6] << 6) + (digit[7] << 3) + digit[0] + a +
                      (bits_set(a) + bits_set(b) + bits_set(c)) * 7 + 179);
    for (s32 i = 0; i < 4; ++i) {
        func_8004DB08(number[i], 3, 0);
        func_8004D468((u32)text_buffer, x + 28 * i, y, 1);
    }
}

/* Two characters. Above 99 the first one is no longer a digit. */
static void write_pair(u8 *text, s16 value, u8 mark) {
    text[0] = (u8)(value / 10 + '0');
    text[1] = (u8)(value % 10 + '0');
    text[2] = mark;
}

/* Writes a time as MM'SS"TT, where TT are sixtieths of a second, or dashes for
 * a race that was not finished. */
ENTRY void func_8005464C(s32 minutes_argument, s32 seconds_argument, s32 fraction_argument) {
    const s16 minutes = (s16)minutes_argument, seconds = (s16)seconds_argument, fraction = (s16)fraction_argument;
    if (minutes >= SIXTY || minutes < 0 || seconds < 0 || fraction < 0) {
        for (s32 i = 0; i < 9; ++i) text_buffer[i] = no_time_text[i];
        return;
    }
    write_pair(&text_buffer[0], minutes, '\'');
    write_pair(&text_buffer[3], seconds, '"');
    write_pair(&text_buffer[6], fraction, 0);
}

static void set_fields(RaceTime *time, s16 value) {
    for (s32 i = HOURS; i <= TICKS; ++i) time->field[i] = value;
}

/* Adds one field and carries at most one, which is enough for two values below
 * sixty. */
static void add_field(RaceTime *sum, const RaceTime *time, s32 field) {
    sum->field[field] = (s16)(sum->field[field] + time->field[field]);
    if (sum->field[field] >= SIXTY) {
        sum->field[field] = (s16)(sum->field[field] - SIXTY);
        ++sum->field[field - 1];
    }
}

/* The race time is the sum of the laps; ten hours and more count as no time. */
ENTRY void func_8005482C(s32 player_argument) {
    const s16 player = (s16)player_argument;
    RaceTime *const sum = race_time(player);
    set_fields(sum, 0);
    for (D_80098730 = 0; D_80098730 < lap_count; ++D_80098730) {
        const RaceTime *const lap = lap_time(player, D_80098730);
        add_field(sum, lap, TICKS);
        add_field(sum, lap, SECONDS);
        add_field(sum, lap, MINUTES);
        sum->field[HOURS] = (s16)(sum->field[HOURS] + lap->field[HOURS]);
        if (sum->field[HOURS] >= 10) {
            set_fields(sum, -1);
            return;
        }
    }
}

/* The championship time is the sum of the rounds so far. A round without a
 * finish, or an hour in all, leaves no time. */
ENTRY void func_80054BCC(s32 player_argument) {
    const s16 player = (s16)player_argument;
    RaceTime *const sum = total_time(player);
    set_fields(sum, 0);
    for (D_80098730 = 1; D_80098730 <= race_round; ++D_80098730) {
        const RaceTime *const time = round_time(player, D_80098730);
        if (time->field[MINUTES] < 0) {
            set_fields(sum, -1);
            return;
        }
        add_field(sum, time, TICKS);
        add_field(sum, time, SECONDS);
        sum->field[MINUTES] = (s16)(sum->field[MINUTES] + time->field[MINUTES]);
        if (sum->field[MINUTES] >= SIXTY) {
            set_fields(sum, -1);
            return;
        }
    }
}
