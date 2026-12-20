#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lambo_pak_storage.h"
static unsigned mod_pak_loads;
static unsigned mod_pak_writes;
void lambo_mod_pak_loaded(void) { ++mod_pak_loads; }
void lambo_mod_pak_written(void) { ++mod_pak_writes; }
#include "recomp.h"

void func_8007F780(uint8_t* rdram, recomp_context* ctx);
void func_8006A7A0(uint8_t* rdram, recomp_context* ctx);
void func_8006A82C(uint8_t* rdram, recomp_context* ctx);
void func_8006A8B4(uint8_t* rdram, recomp_context* ctx);
void func_8006A910(uint8_t* rdram, recomp_context* ctx);

static int rumble_state;
static int motor_init_calls;
typedef struct { uint16_t button; signed char stick_x; signed char stick_y; unsigned char err_no; } TestPad;
static TestPad test_pads[4];

void osContGetReadData(void* pads) {
    memcpy(pads, test_pads, sizeof(test_pads));
}

int osContSetCh(uint8_t* rdram, unsigned char ch) {
    (void)rdram;
    (void)ch;
    return 0;
}

void osContStartReadData_recomp(uint8_t* rdram, recomp_context* ctx) {
    (void)rdram;
    (void)ctx;
}

void lambo_pak_set_rumble(int on) {
    rumble_state = on;
}

void osSetEventMesg_recomp(uint8_t* rdram, recomp_context* ctx) {
    (void)rdram;
    (void)ctx;
}

void func_8007AF60(uint8_t* rdram, recomp_context* ctx) {
    (void)rdram;
    (void)ctx;
    motor_init_calls++;
}

int main(void) {
    static const char* pak_path = "controller_pak_joybus_test.mpk";
    static const char* port_paths[4] = {
        "controller_pak_joybus_test.mpk",
        "controller_pak_joybus_test.p2.mpk",
        "controller_pak_joybus_test.p3.mpk",
        "controller_pak_joybus_test.p4.mpk"
    };
    uint8_t* rdram = calloc(1, 0x800000);
    recomp_context ctx = { 0 };
    gpr pak_status = (gpr)(int32_t)0x8011C6D0u;
    gpr rumble_present = (gpr)(int32_t)0x80110F08u;
    gpr rumble_active = (gpr)(int32_t)0x80110F18u;
    gpr rumble_request = (gpr)(int32_t)0x80110F28u;

    if (rdram == NULL) {
        fprintf(stderr, "failed to allocate RDRAM\n");
        return 1;
    }

    for (int channel = 0; channel < 4; ++channel) remove(port_paths[channel]);
    lambo_pak_storage_configure(pak_path);

    /* Exercise the actual guest PIF bridge, not just host input snapshots. */
    for (int channel = 0; channel < 4; ++channel) {
        int offset = channel * 8;
        test_pads[channel].button = (uint16_t)(0x8001u >> channel);
        test_pads[channel].stick_x = (signed char)(20 + channel);
        test_pads[channel].stick_y = (signed char)(-40 - channel);
        MEM_B(offset, pak_status) = (signed char)0xFF;
        MEM_B(offset + 1, pak_status) = 1;
        MEM_B(offset + 2, pak_status) = 4;
        MEM_B(offset + 3, pak_status) = 1;
    }
    MEM_B(32, pak_status) = (signed char)0xFE;
    ctx.r5 = pak_status;
    func_8007F780(rdram, &ctx);
    for (int channel = 0; channel < 4; ++channel) {
        int offset = channel * 8 + 4;
        unsigned button = (MEM_BU(offset, pak_status) << 8) | MEM_BU(offset + 1, pak_status);
        if (button != test_pads[channel].button ||
            MEM_B(offset + 2, pak_status) != test_pads[channel].stick_x ||
            MEM_B(offset + 3, pak_status) != test_pads[channel].stick_y) {
            fprintf(stderr, "Joybus lost player %d input\n", channel + 1);
            free(rdram);
            return 1;
        }
    }
    memset(test_pads, 0, sizeof(test_pads));

    for (int channel = 0; channel < 4; ++channel) {
        int frame;
        memset(rdram + 0x11C6D0u, 0, 0x40);
        for (frame = 0; frame < channel; ++frame)
            MEM_B(frame, pak_status) = 0x00;
        MEM_B(channel, pak_status) = 0x01;
        MEM_B(channel + 1, pak_status) = 0x03;
        MEM_B(channel + 2, pak_status) = 0x00;
        MEM_B(channel + 6, pak_status) = (signed char)0xFE;
        ctx.r5 = pak_status;
        func_8007F780(rdram, &ctx);
        if (MEM_BU(channel + 3, pak_status) != 0x05 ||
            MEM_BU(channel + 4, pak_status) != 0x00 ||
            MEM_BU(channel + 5, pak_status) != 0x01) {
            fprintf(stderr, "channel-%d status did not report its Controller Pak\n", channel);
            free(rdram);
            return 1;
        }
    }

    ctx.r5 = pak_status;
    MEM_B(0, pak_status) = (signed char)0xFE;
    MEM_W(0, rumble_present) = 1;
    MEM_W(4, rumble_present) = 1;

    func_8007F780(rdram, &ctx);

    if (MEM_W(0, rumble_present) != 0 || MEM_W(4, rumble_present) != 0) {
        fprintf(stderr, "Controller Pak poll left a Rumble Pak present flag set\n");
        free(rdram);
        return 1;
    }

    for (unsigned block = 0; block < 20; ++block) {
        const unsigned address = 0x500u + block * 0x20u;
        memset(rdram + 0x11C6D0u, 0, 0x40);
        MEM_B(0, pak_status) = (signed char)0xFF;
        MEM_B(1, pak_status) = 0x23;
        MEM_B(2, pak_status) = 0x01;
        MEM_B(3, pak_status) = 0x03;
        MEM_B(4, pak_status) = (signed char)(address >> 8);
        MEM_B(5, pak_status) = (signed char)address;
        for (unsigned byte = 0; byte < 32; ++byte)
            MEM_B(6 + byte, pak_status) = (signed char)(block + byte);
        MEM_B(39, pak_status) = (signed char)0xFE;
        ctx.r5 = pak_status;
        func_8007F780(rdram, &ctx);
    }
    /* Nonzero-channel frames skip the preceding channels, then use the same
     * write shape. They must persist to their derived images rather than
     * clobbering port one. */
    for (int channel = 1; channel < 4; ++channel) {
        const unsigned address = 0x500u + (unsigned)channel * 0x20u;
        const unsigned marker = 0x80u + (unsigned)channel * 0x20u;
        int frame;
        memset(rdram + 0x11C6D0u, 0, 0x40);
        for (frame = 0; frame < channel; ++frame)
            MEM_B(frame, pak_status) = 0x00;
        MEM_B(channel, pak_status) = 0x23;
        MEM_B(channel + 1, pak_status) = 0x01;
        MEM_B(channel + 2, pak_status) = 0x03;
        MEM_B(channel + 3, pak_status) = (signed char)(address >> 8);
        MEM_B(channel + 4, pak_status) = (signed char)address;
        for (unsigned byte = 0; byte < 32; ++byte)
            MEM_B(channel + 5 + (int)byte, pak_status) = (signed char)(marker + byte);
        MEM_B(channel + 38, pak_status) = (signed char)0xFE;
        ctx.r5 = pak_status;
        func_8007F780(rdram, &ctx);
    }
    for (int channel = 1; channel < 4; ++channel) {
        const unsigned address = 0x500u + (unsigned)channel * 0x20u;
        const unsigned marker = 0x80u + (unsigned)channel * 0x20u;
        int frame;
        memset(rdram + 0x11C6D0u, 0, 0x40);
        for (frame = 0; frame < channel; ++frame)
            MEM_B(frame, pak_status) = 0x00;
        MEM_B(channel, pak_status) = 0x03;
        MEM_B(channel + 1, pak_status) = 33;
        MEM_B(channel + 2, pak_status) = 0x02;
        MEM_B(channel + 3, pak_status) = (signed char)(address >> 8);
        MEM_B(channel + 4, pak_status) = (signed char)address;
        MEM_B(channel + 38, pak_status) = (signed char)0xFE;
        ctx.r5 = pak_status;
        func_8007F780(rdram, &ctx);
        if (MEM_BU(channel + 5, pak_status) != marker ||
            MEM_BU(channel + 36, pak_status) != marker + 31u) {
            fprintf(stderr, "channel-%d Pak read did not come from its own image\n", channel);
            free(rdram);
            return 1;
        }
    }
    {
        FILE* synchronous_write = fopen(pak_path, "rb");
        if (synchronous_write != NULL) {
            fprintf(stderr, "Joybus block write synchronously published the Pak\n");
            fclose(synchronous_write);
            free(rdram);
            return 1;
        }
    }
    if (!lambo_pak_storage_flush().ok) {
        fprintf(stderr, "batched Joybus Pak writes did not flush\n");
        free(rdram);
        return 1;
    }
    for (int channel = 1; channel < 4; ++channel) {
        const unsigned address = 0x500u + (unsigned)channel * 0x20u;
        const unsigned marker = 0x80u + (unsigned)channel * 0x20u;
        FILE* port_file = fopen(port_paths[channel], "rb");
        unsigned char block[32];
        size_t got;
        if (port_file == NULL) {
            fprintf(stderr, "channel-%d Pak write did not create its own file\n", channel);
            free(rdram);
            return 1;
        }
        if (fseek(port_file, (long)address, SEEK_SET) != 0 ||
            (got = fread(block, 1, sizeof(block), port_file)) != sizeof(block) ||
            block[0] != marker || block[31] != marker + 31u) {
            fprintf(stderr, "channel-%d Pak write landed in the wrong image\n", channel);
            fclose(port_file);
            free(rdram);
            return 1;
        }
        fclose(port_file);
    }

    ctx.r4 = 0;
    ctx.r5 = 0x32;
    func_8006A8B4(rdram, &ctx);
    if (MEM_W(0, rumble_request) != 0x32) {
        fprintf(stderr, "native rumble request was lost while the Controller Pak was present\n");
        free(rdram);
        return 1;
    }

    ctx.r4 = 0;
    func_8006A7A0(rdram, &ctx);
    if (rumble_state != 1 || MEM_W(0, rumble_active) != 1) {
        fprintf(stderr, "native rumble start did not preserve the game's motor state\n");
        free(rdram);
        return 1;
    }

    func_8006A82C(rdram, &ctx);
    if (rumble_state != 0 || MEM_W(0, rumble_active) != 0) {
        fprintf(stderr, "native rumble stop did not preserve the game's motor state\n");
        free(rdram);
        return 1;
    }

    MEM_W(0, rumble_request) = 0x50;
    func_8006A910(rdram, &ctx);
    if (rumble_state != 1 || MEM_W(0, rumble_active) != 1) {
        fprintf(stderr, "rumble engine ignored a hard-on request while the Controller Pak was present\n");
        free(rdram);
        return 1;
    }

    MEM_W(0, rumble_request) = 3;
    func_8006A910(rdram, &ctx);
    if (rumble_state != 0 || MEM_W(0, rumble_active) != 0 ||
        MEM_W(0, rumble_request) != 0 || motor_init_calls != 1) {
        fprintf(stderr, "rumble engine did not run the stop path while the Controller Pak was present\n");
        free(rdram);
        return 1;
    }

    lambo_pak_storage_shutdown();
    if (mod_pak_loads != 4 || mod_pak_writes != 23) {
        fprintf(stderr, "mod notifications did not match per-port Pak initialization/block writes\n");
        free(rdram);
        return 1;
    }
    for (int channel = 0; channel < 4; ++channel) remove(port_paths[channel]);
    free(rdram);
    return 0;
}
