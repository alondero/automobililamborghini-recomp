#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../miyoo/hh/hh_joybus.h"

static int failures;
#define CHECK(cond) do { if (!(cond)) { printf("FAIL line %d: %s\n", __LINE__, #cond); failures++; } } while (0)

static uint8_t pak[JOYBUS_PAK_SIZE];
static const struct joybus_pad pad = { 0x8001u, 0x12, -3 };

static void fresh(uint8_t frame[JOYBUS_FRAME]) {
    memset(frame, 0xFF, JOYBUS_FRAME);
    for (int i = 0; i < JOYBUS_PAK_SIZE; i++) pak[i] = (uint8_t)(i * 7 + 1);
}

static void port_one_reads_the_pad(void) {
    uint8_t f[JOYBUS_FRAME];
    fresh(f);
    f[0] = 1; f[1] = 4; f[2] = 0x01;
    f[7] = 1; f[8] = 4; f[9] = 0x01;
    f[14] = 0xFE;
    CHECK(joybus_answer(f, pak, &pad) == 0);
    CHECK(f[3] == 0x80 && f[4] == 0x01 && f[5] == 0x12 && f[6] == 0xFD);
    CHECK(f[10] == 0 && f[11] == 0 && f[12] == 0 && f[13] == 0);
}

static void pak_block_round_trip(void) {
    uint8_t f[JOYBUS_FRAME];
    fresh(f);
    f[0] = 35; f[1] = 1; f[2] = 0x03; f[3] = 0x02; f[4] = 0x40;
    for (int k = 0; k < 32; k++) f[5 + k] = (uint8_t)(0xA0 + k);
    f[38] = 0xFE;
    CHECK(joybus_answer(f, pak, &pad) == 1);
    CHECK(pak[0x240] == 0xA0 && pak[0x25F] == 0xBF);
    CHECK(f[37] == joybus_data_crc(f + 5));

    fresh(f);
    pak[0x240] = 0x5A;
    f[0] = 3; f[1] = 33; f[2] = 0x02; f[3] = 0x02; f[4] = 0x40;
    f[38] = 0xFE;
    CHECK(joybus_answer(f, pak, &pad) == 0);
    CHECK(f[5] == 0x5A && f[5 + 31] == pak[0x25F]);
    CHECK(f[37] == joybus_data_crc(f + 5));
}

/* With no payload there is no command byte: the byte after the header belongs to the answer or the next channel. */
static void a_frame_without_a_command_is_an_error(void) {
    uint8_t f[JOYBUS_FRAME];
    fresh(f);
    f[0] = 0x40; f[1] = 4;                 /* tx 0 (bit 6 is not part of the count), rx 4 */
    f[2] = 0x01; f[3] = 0x77; f[4] = 0x77; f[5] = 0x77;
    f[6] = 1; f[7] = 4; f[8] = 0x01;       /* port 2 */
    f[13] = 0xFE;
    joybus_answer(f, pak, &pad);
    CHECK(f[1] == (4 | 0x80));
    CHECK(f[2] == 0x01 && f[3] == 0x77 && f[4] == 0x77 && f[5] == 0x77);
    CHECK(f[9] == 0 && f[10] == 0);
}

/* A pak read without its two address bytes must not take them from the answer area. */
static void a_pak_read_without_an_address_answers_as_an_empty_socket(void) {
    uint8_t f[JOYBUS_FRAME];
    fresh(f);
    f[0] = 1; f[1] = 33; f[2] = 0x02;
    f[3] = 0x02; f[4] = 0x40;              /* answer bytes that look like an address */
    f[36] = 0xFE;
    joybus_answer(f, pak, &pad);
    for (int k = 0; k < 32; k++) CHECK(f[3 + k] == 0);
    CHECK(f[35] == 0xFF);
}

/* A pak write shorter than address plus block must not store bytes from outside its payload. */
static void a_short_pak_write_stores_nothing(void) {
    uint8_t f[JOYBUS_FRAME];
    fresh(f);
    f[0] = 3; f[1] = 1; f[2] = 0x03; f[3] = 0x02; f[4] = 0x40;
    f[6] = 0xFE;
    CHECK(joybus_answer(f, pak, &pad) == 0);
    CHECK(pak[0x240] == (uint8_t)(0x240 * 7 + 1));
    CHECK(f[1] == (1 | 0x80));
}

int main(void) {
    port_one_reads_the_pad();
    pak_block_round_trip();
    a_frame_without_a_command_is_an_error();
    a_pak_read_without_an_address_answers_as_an_empty_socket();
    a_short_pak_write_stores_nothing();
    if (failures) return 1;
    puts("ok");
    return 0;
}
