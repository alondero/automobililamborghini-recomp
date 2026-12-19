/* The PIF's answer to a 64-byte joybus command buffer: 0x00 skips a channel, 0xFF pads, 0xFE ends, 0xFD resets a
 * channel, anything else is [tx][rx][command and arguments][response]. Port 1 holds a standard controller with a
 * Controller Pak; ports 2 to 4 hold controllers with nothing in them and no input. */
#ifndef HH_JOYBUS_H
#define HH_JOYBUS_H
#include <stdint.h>

#define JOYBUS_FRAME 0x40
#define JOYBUS_PAK_SIZE 0x8000
#define JOYBUS_PAK_BLOCK 32

struct joybus_pad {
    unsigned buttons;
    int stick_x, stick_y;
};

static inline uint8_t joybus_data_crc(const uint8_t *data)
{
    uint8_t crc = 0;
    int i, b;
    for (i = 0; i <= 32; i++)
        for (b = 7; b >= 0; b--) {
            const uint8_t x = (crc & 0x80) ? 0x85 : 0;
            crc = (uint8_t)(crc << 1);
            if (i < 32 && (data[i] & (1u << b)))
                crc |= 1;
            crc ^= x;
        }
    return crc;
}

/* Answers `frame` in place. Returns 1 when a block of `pak` was written. */
static inline int joybus_answer(uint8_t frame[JOYBUS_FRAME], uint8_t pak[JOYBUS_PAK_SIZE], const struct joybus_pad *pad)
{
    int pos = 0, channel = 0, wrote = 0;
    while (pos < JOYBUS_FRAME) {
        const unsigned t = frame[pos];
        int tx, rx, k;
        unsigned cmd;
        uint8_t *resp;
        if (t == 0xFE)
            break;
        if (t == 0xFF) { pos++; continue; }
        if (t == 0x00 || t == 0xFD) { pos++; channel++; continue; }
        if (pos + 2 > JOYBUS_FRAME)
            break;
        tx = (int)(t & 0x3F);
        rx = (int)(frame[pos + 1] & 0x3F);
        if (pos + 2 + tx + rx > JOYBUS_FRAME)
            break;
        if (tx == 0) { /* no command byte: what follows the header is the answer area */
            frame[pos + 1] = (uint8_t)(rx | 0x80);
            pos += 2 + rx;
            channel++;
            continue;
        }
        cmd = frame[pos + 2];
        frame[pos + 1] = (uint8_t)rx; /* clear stale error bits */
        resp = frame + pos + 2 + tx;
        if (channel >= 4) {
            frame[pos + 1] = (uint8_t)(rx | 0x80);
        } else switch (cmd) {
        case 0x00: case 0xFF: /* status / reset */
            if (rx > 0) resp[0] = 0x05;
            if (rx > 1) resp[1] = 0x00;
            if (rx > 2) resp[2] = channel == 0 ? 0x01 : 0x00; /* bit 0: a pak is present */
            break;
        case 0x01: /* read: buttons high, low, stick x, y */
            if (rx > 0) resp[0] = channel == 0 ? (uint8_t)(pad->buttons >> 8) : 0;
            if (rx > 1) resp[1] = channel == 0 ? (uint8_t)pad->buttons : 0;
            if (rx > 2) resp[2] = channel == 0 ? (uint8_t)pad->stick_x : 0;
            if (rx > 3) resp[3] = channel == 0 ? (uint8_t)pad->stick_y : 0;
            break;
        case 0x02: /* pak read: 32 bytes and their CRC */
            if (channel == 0 && tx >= 3 && rx == 33) {
                const unsigned addr = (unsigned)(frame[pos + 3] << 8 | frame[pos + 4]) & 0xFFE0u;
                for (k = 0; k < JOYBUS_PAK_BLOCK; k++)
                    resp[k] = addr >= 0x8000u ? 0 : pak[(addr + k) & 0x7FFFu];
                if (addr >= 0x8000u)
                    resp[31] = 0x80; /* the bank register's echo */
                resp[32] = joybus_data_crc(resp);
            } else { /* an empty socket answers zeroes and an inverted CRC */
                for (k = 0; k + 1 < rx; k++)
                    resp[k] = 0;
                if (rx > 0)
                    resp[rx - 1] = 0xFF;
            }
            break;
        case 0x03: { /* pak write: two address bytes, 32 bytes; the answer is their CRC */
            const uint8_t *data = frame + pos + 5;
            uint8_t crc;
            if (tx < 3 + JOYBUS_PAK_BLOCK) {
                frame[pos + 1] = (uint8_t)(rx | 0x80);
                break;
            }
            crc = joybus_data_crc(data);
            if (channel == 0) {
                const unsigned addr = (unsigned)(frame[pos + 3] << 8 | frame[pos + 4]) & 0xFFE0u;
                if (addr < 0x8000u) {
                    for (k = 0; k < JOYBUS_PAK_BLOCK; k++)
                        pak[addr + k] = data[k];
                    wrote = 1;
                }
                if (rx > 0) resp[0] = crc;
            } else if (rx > 0) {
                resp[0] = (uint8_t)(crc ^ 0xFF);
            }
            break;
        }
        default:
            frame[pos + 1] = (uint8_t)(rx | 0x80);
            break;
        }
        pos += 2 + tx + rx;
        channel++;
    }
    return wrote;
}
#endif
