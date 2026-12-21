#include "race_ai.h"

/* Recovered USA race/AI control body, runtime 0x8002C77C..0x80030D58
 * (ROM 0x2D37C..0x31958). The function runs on the game thread. It selects
 * the active racer channel and vehicle, walks waypoint/range records,
 * updates steering/throttle/brake requests, and issues ordered services.
 * Unknown offsets stay uncontracted; float/double operation order and signed
 * halfword narrowing are preserved. The only host query is the optional
 * maneuver-value cap at the original 0x8002FEFC/0x8002FF14 sites. */
__attribute__((section(".recomp_patch")))
void func_8002D37C(void) {
    s16 sp46;
    s16 sp44;
    f32 sp40;
    f32 sp3C;
    f32 sp38;
    f32 temp_f0;
    f32 temp_f10;
    f32 temp_f10_2;
    f32 temp_f10_3;
    f32 temp_f10_4;
    f32 temp_f10_5;
    f32 temp_f10_6;
    f32 temp_f16_2;
    f32 temp_f16_3;
    f32 temp_f16_4;
    f32 temp_f16_5;
    f32 temp_f18;
    f32 temp_f18_3;
    f32 temp_f18_4;
    f32 temp_f18_5;
    f32 temp_f18_7;
    f32 temp_f4;
    f32 temp_f4_2;
    f32 temp_f4_3;
    f32 temp_f4_4;
    f32 temp_f4_5;
    f32 temp_f4_8;
    f32 temp_f6;
    f32 temp_f6_3;
    f32 temp_f6_4;
    f32 temp_f6_5;
    f32 temp_f6_6;
    f32 temp_f8;
    f32 temp_f8_3;
    f32 temp_f8_4;
    f32 temp_f8_5;
    f64 temp_f16;
    f64 temp_f16_6;
    f64 temp_f18_2;
    f64 temp_f18_6;
    f64 temp_f4_6;
    f64 temp_f4_7;
    f64 temp_f6_2;
    f64 temp_f8_2;
    s16 temp_s0;
    s16 temp_s0_10;
    s16 temp_s0_11;
    s16 temp_s0_12;
    s16 temp_s0_13;
    s16 temp_s0_14;
    s16 temp_s0_15;
    s16 temp_s0_2;
    s16 temp_s0_3;
    s16 temp_s0_4;
    s16 temp_s0_5;
    s16 temp_s0_6;
    s16 temp_s0_7;
    s16 temp_s0_8;
    s16 temp_s0_9;
    s16 temp_t0_3;
    s16 temp_t1;
    s16 temp_t1_5;
    s16 temp_t1_6;
    s16 temp_t1_7;
    s16 temp_t2_2;
    s16 temp_t3_5;
    s16 temp_t3_6;
    s16 temp_t5_3;
    s16 temp_t7;
    s16 temp_t7_2;
    s16 temp_t7_3;
    s16 temp_t7_4;
    s16 temp_t7_5;
    s16 temp_t8_2;
    s16 temp_t9_3;
    s16 temp_t9_4;
    s32 temp_t0;
    s32 temp_t0_2;
    s32 temp_t1_2;
    s32 temp_t1_3;
    s32 temp_t3;
    s32 temp_t4;
    s32 temp_t5;
    s32 temp_t5_2;
    s32 temp_t5_5;
    s32 temp_t6;
    s32 temp_t7_6;
    s32 temp_t8_4;
    s32 temp_t8_5;
    u32 temp_t0_4;
    u32 temp_t1_10;
    u32 temp_t1_4;
    u32 temp_t1_8;
    u32 temp_t1_9;
    u32 temp_t2;
    u32 temp_t2_3;
    u32 temp_t3_2;
    u32 temp_t3_3;
    u32 temp_t3_4;
    u32 temp_t3_7;
    u32 temp_t3_8;
    u32 temp_t3_9;
    u32 temp_t4_2;
    u32 temp_t4_3;
    u32 temp_t5_4;
    u32 temp_t6_2;
    u32 temp_t7_7;
    u32 temp_t7_8;
    u32 temp_t8;
    u32 temp_t8_3;
    u32 temp_t8_6;
    u32 temp_t9;
    u32 temp_t9_2;
    u32 temp_t9_5;
    u32 temp_t9_6;
    u32 temp_t9_7;
    if (GUEST_FIELD(race_racer_at(race_channel), s16 *, 0x30) != 0) {
        temp_t2 = (u32)race_racer_at(race_channel);
        GUEST_FIELD(temp_t2, s16 *, 0x30) = (s16) (GUEST_FIELD(temp_t2, s16 *, 0x30) - 1);
    }
    temp_t8 = (u32)race_racer_at(race_channel);
    GUEST_FIELD(temp_t8, s16 *, 0x2E) = (s16) (GUEST_FIELD(temp_t8, s16 *, 0x2E) - GUEST_FIELD(((race_difficulty * 2) + 0x80090000), s16 *, -0x6BFC));
    D_800986A0 = GUEST_FIELD(race_racer_at(race_channel), s16 *, 0xc);
    D_800CE688 = GUEST_FIELD(race_racer_at(race_channel), s16 *, 0xe);
    D_800986D8 = 0;
    do {
        GUEST_FIELD(race_checkpoints_addr + (u32)(D_800986D8) * 0x24u, s16 *, 0x0) = (s16) D_800CE688;
        temp_s0 = D_800CE688 + 1;
        D_800CE68A = temp_s0;
        if (GUEST_FIELD(race_ranges_addr + (u32)(D_800986A0) * 0x10u, s16 *, 0x2) < temp_s0) {
            D_800CE68A = (s16) GUEST_FIELD((GUEST_FIELD(((D_800986A0 * 0x10) + race_ranges_addr), s16 *, 6) * 0x10), s16 *, race_ranges_addr);
        }
        temp_s0_2 = D_800CE688 - 1;
        D_800CE68C = temp_s0_2;
        if (temp_s0_2 < GUEST_FIELD(race_ranges_addr + (u32)(D_800986A0) * 0x10u, s16 *, 0x0)) {
            D_800CE68C = (s16) GUEST_FIELD(((GUEST_FIELD(((D_800986A0 * 0x10) + race_ranges_addr), s16 *, 4) * 0x10) + race_ranges_addr), s16 *, 2);
        }
        temp_t1_2 = race_point_table;
        D_FLT_800A2BB0 = GUEST_FIELD(temp_t1_2 + (D_800CE68A * 0x10), f32 *, 0) - GUEST_FIELD(temp_t1_2 + (D_800CE68C * 0x10), f32 *, 0);
        temp_t3 = race_point_table;
        D_FLT_800A2BB8 = GUEST_FIELD((temp_t3 + (D_800CE68A * 0x10)), f32 *, 4) - GUEST_FIELD((temp_t3 + (D_800CE68C * 0x10)), f32 *, 4);
        temp_f4 = D_FLT_800A2BB0;
        temp_f8 = D_FLT_800A2BB8;
        D_FLT_800CE790 = 1.0f / func_80075720((temp_f4 * temp_f4) + (temp_f8 * temp_f8));
        temp_f6 = D_FLT_800A2BB0 * D_FLT_800CE790;
        D_FLT_800A2BB0 = temp_f6;
        GUEST_FIELD(race_checkpoints_addr + (u32)(D_800986D8) * 0x24u, f32 *, 0x14) = temp_f6;
        temp_f18 = D_FLT_800A2BB8 * D_FLT_800CE790;
        D_FLT_800A2BB8 = temp_f18;
        GUEST_FIELD(race_checkpoints_addr + (u32)(D_800986D8) * 0x24u, f32 *, 0x18) = temp_f18;
        if (D_800986D8 != 0) {
            D_FLT_800CE7C8 = (D_FLT_800A2BB0 * D_FLT_800988E4) + (D_FLT_800A2BB8 * D_FLT_80098CD0);
            D_FLT_800CE7C0 = (D_FLT_800A2BB0 * D_FLT_80098CD0) - (D_FLT_800A2BB8 * D_FLT_800988E4);
            D_FLT_800CE788 = func_80037F5C(D_FLT_800CE7C8, D_FLT_800CE7C0);
            if (D_DBL_8008DD78 < (f64) D_FLT_800CE788) {
                D_FLT_800CE788 = (f32) ((f64) D_FLT_800CE788 - D_DBL_8008DD80);
            }
            GUEST_FIELD(race_checkpoints_addr + (u32)(D_800986D8) * 0x24u, f32 *, 0x10) = (f32) D_FLT_800CE788;
            D_FLT_800CE788 = (f32) (D_FLT_800CE788 / (f32) (s32) ((u32) 1u << (((u32) D_800986D8 + 0x1Fu) & 31u)));
            GUEST_FIELD(race_checkpoints_addr + (u32)(D_800986D8) * 0x24u, f32 *, 0xc) = (f32) D_FLT_800CE788;
        } else {
            GUEST_FIELD(race_checkpoints_addr + (u32)(D_800986D8) * 0x24u, f32 *, 0xc) = 0.0f;
            GUEST_FIELD(race_checkpoints_addr + (u32)(D_800986D8) * 0x24u, f32 *, 0x10) = 0.0f;
            D_FLT_800988E4 = (f32) D_FLT_800A2BB0;
            D_FLT_80098CD0 = (f32) D_FLT_800A2BB8;
        }
        if (D_800CE7A8 == 0) {
            temp_s0_3 = D_800CE688 + GUEST_FIELD(((D_800986D8 * 2) + 0x80090000), s16 *, -0x6CA8);
            D_800CE688 = temp_s0_3;
            if ((GUEST_FIELD(race_ranges_addr + (u32)(D_800986A0) * 0x10u, s16 *, 0x2) < temp_s0_3) && (GUEST_FIELD(race_ranges_addr + (u32)(D_800986A0) * 0x10u, s16 *, 0x2) < D_800CE688)) {
                do {
                    temp_t9 = (D_800986A0 * 0x10) + race_ranges_addr;
                    D_800CE688 = (s16) (((D_800CE688 - GUEST_FIELD(temp_t9, s16 *, 2)) + GUEST_FIELD((GUEST_FIELD(temp_t9, s16 *, 6) * 0x10), s16 *, race_ranges_addr)) - 1);
                    D_800986A0 = (s16) GUEST_FIELD(race_ranges_addr + (u32)(D_800986A0) * 0x10u, s16 *, 0x6);
                } while (GUEST_FIELD(race_ranges_addr + (u32)(D_800986A0) * 0x10u, s16 *, 0x2) < D_800CE688);
            }
        } else {
            temp_s0_4 = D_800CE688 - GUEST_FIELD(((D_800986D8 * 2) + 0x80090000), s16 *, -0x6CA8);
            D_800CE688 = temp_s0_4;
            if ((temp_s0_4 < GUEST_FIELD(race_ranges_addr + (u32)(D_800986A0) * 0x10u, s16 *, 0x0)) && (D_800CE688 < GUEST_FIELD(race_ranges_addr + (u32)(D_800986A0) * 0x10u, s16 *, 0x0))) {
                do {
                    temp_t1_3 = D_800986A0 * 0x10;
                    D_800CE688 = (s16) ((D_800CE688 - GUEST_FIELD(temp_t1_3, s16 *, race_ranges_addr)) + GUEST_FIELD(((GUEST_FIELD((temp_t1_3 + race_ranges_addr), s16 *, 4) * 0x10) + race_ranges_addr), s16 *, 2) + 1);
                    D_800986A0 = (s16) GUEST_FIELD(race_ranges_addr + (u32)(D_800986A0) * 0x10u, s16 *, 0x4);
                } while (D_800CE688 < GUEST_FIELD(race_ranges_addr + (u32)(D_800986A0) * 0x10u, s16 *, 0x0));
            }
        }
        temp_t1 = D_800986D8 + 1;
        D_800986D8 = temp_t1;
    } while (temp_t1 < 5);
    sp40 = 0.0f;
    D_FLT_800CE788 = (f32) (GUEST_FIELD(race_checkpoints_addr, f32 *, 0x30) - GUEST_FIELD(race_checkpoints_addr, f32 *, 0xc));
    if ((f64) D_FLT_800CE788 > 15.0) {
        D_FLT_800CE788 = 15.0f;
    }
    if ((f64) D_FLT_800CE788 < -15.0) {
        D_FLT_800CE788 = -15.0f;
    }
    sp40 += D_FLT_800CE788 * GUEST_FIELD(((race_difficulty * 4) + 0x80090000), f32 *, -0x6BB4);
    D_FLT_800CE788 = (f32) (GUEST_FIELD(race_checkpoints_addr, f32 *, 0x54) - GUEST_FIELD(race_checkpoints_addr, f32 *, 0x30));
    if ((f64) D_FLT_800CE788 > 15.0) {
        D_FLT_800CE788 = 15.0f;
    }
    if ((f64) D_FLT_800CE788 < -15.0) {
        D_FLT_800CE788 = -15.0f;
    }
    sp40 += D_FLT_800CE788 * GUEST_FIELD(((race_difficulty * 4) + 0x80090000), f32 *, -0x6BAC);
    D_FLT_800CE788 = (f32) (GUEST_FIELD(race_checkpoints_addr, f32 *, 0x78) - GUEST_FIELD(race_checkpoints_addr, f32 *, 0x54));
    if ((f64) D_FLT_800CE788 > 15.0) {
        D_FLT_800CE788 = 15.0f;
    }
    if ((f64) D_FLT_800CE788 < -15.0) {
        D_FLT_800CE788 = -15.0f;
    }
    sp40 += D_FLT_800CE788 * GUEST_FIELD(((race_difficulty * 4) + 0x80090000), f32 *, -0x6BA4);
    D_FLT_800CE788 = (f32) (GUEST_FIELD(race_checkpoints_addr, f32 *, 0x9c) - GUEST_FIELD(race_checkpoints_addr, f32 *, 0x78));
    if ((f64) D_FLT_800CE788 > 15.0) {
        D_FLT_800CE788 = 15.0f;
    }
    if ((f64) D_FLT_800CE788 < -15.0) {
        D_FLT_800CE788 = -15.0f;
    }
    sp40 += D_FLT_800CE788 * GUEST_FIELD(((race_difficulty * 4) + 0x80090000), f32 *, -0x6B9C);
    sp40 *= GUEST_FIELD(((race_circuit * 4) + 0x80090000), f32 *, -0x6C54);
    if (GUEST_FIELD(((race_difficulty * 0x18) + (race_circuit * 4) + 0x80090000), f32 *, -0x6C84) < sp40) {
        sp40 = GUEST_FIELD(((race_difficulty * 0x18) + (race_circuit * 4) + 0x80090000), f32 *, -0x6C84);
    }
    if (sp40 < -GUEST_FIELD(((race_difficulty * 0x18) + (race_circuit * 4) + 0x80090000), f32 *, -0x6C84)) {
        sp40 = -GUEST_FIELD(((race_difficulty * 0x18) + (race_circuit * 4) + 0x80090000), f32 *, -0x6C84);
    }
    temp_t1_4 = (u32)race_racer_at(race_channel);
    GUEST_FIELD(temp_t1_4, s16 *, 0x32) = (s16) (GUEST_FIELD(temp_t1_4, s16 *, 0x32) + 1);
    if (GUEST_FIELD(race_racer_at(race_channel), s16 *, 0x32) >= 0x259) {
        GUEST_FIELD(race_racer_at(race_channel), s16 *, 0x32) = 0;
        temp_t3_2 = (u32)race_racer_at(race_channel);
        GUEST_FIELD(temp_t3_2, s16 *, 0x34) = (s16) (GUEST_FIELD(temp_t3_2, s16 *, 0x34) + 1);
        if (GUEST_FIELD(race_racer_at(race_channel), s16 *, 0x34) >= 0x10) {
            GUEST_FIELD(race_racer_at(race_channel), s16 *, 0x34) = 0;
        }
    }
    D_FLT_800CE790 = (f32) (GUEST_FIELD(race_checkpoints_addr, f32 *, 0x58) + GUEST_FIELD(race_checkpoints_addr, f32 *, 0x34));
    temp_f18_2 = (f64) D_FLT_800CE790;
    if ((temp_f18_2 < 2.5) && (temp_f18_2 > -2.5)) {
        if (race_difficulty == 0) {
            sp40 += GUEST_FIELD(((GUEST_FIELD(race_racer_at(race_channel), s16 *, 0x34) * 4) + 0x80090000), f32 *, -0x6C3C) * 10.0f;
        } else {
            sp40 += GUEST_FIELD(((GUEST_FIELD(race_racer_at(race_channel), s16 *, 0x34) * 4) + 0x80090000), f32 *, -0x6C3C) * 5.0f;
        }
    } else if (race_difficulty == 0) {
        sp40 += GUEST_FIELD(((GUEST_FIELD(race_racer_at(race_channel), s16 *, 0x34) * 4) + 0x80090000), f32 *, -0x6C3C) * 5.0f;
    } else {
        sp40 += GUEST_FIELD(((GUEST_FIELD(race_racer_at(race_channel), s16 *, 0x34) * 4) + 0x80090000), f32 *, -0x6C3C);
    }
    D_FLT_800CE788 = (f32) GUEST_FIELD(race_checkpoints_addr, f32 *, 0x58);
    if (D_DBL_8008DD88 < (f64) GUEST_FIELD(race_checkpoints_addr, f32 *, 0xa0)) {
        temp_f8_2 = (f64) D_FLT_800CE788;
        if ((temp_f8_2 < 6.0) && (temp_f8_2 > -6.0)) {
            sp40 = -GUEST_FIELD(((race_difficulty * 0x18) + (race_circuit * 4) + 0x80090000), f32 *, -0x6C84);
        }
    }
    if ((f64) GUEST_FIELD(race_checkpoints_addr, f32 *, 0xa0) < D_DBL_8008DD90) {
        temp_f16 = (f64) D_FLT_800CE788;
        if ((temp_f16 < 6.0) && (temp_f16 > -6.0)) {
            sp40 = GUEST_FIELD(((race_difficulty * 0x18) + (race_circuit * 4) + 0x80090000), f32 *, -0x6C84);
        }
    }
    GUEST_FIELD(race_racer_at(race_channel), s16 *, 0x2c) = (s16) (s32) sp40;
    sp46 = GUEST_FIELD(((race_difficulty * 0xC) + (race_circuit * 2) + 0x80090000), s16 *, -0x6C9C);
    temp_t7 = ((s32) (GUEST_FIELD(race_vehicle_at(update_vehicle_index), s32 *, 0x90) + 0x20) >> 6) - 3;
    D_800986F8 = temp_t7;
    if (temp_t7 > 0) {
        sp46 += D_800986F8;
    }
    sp3C = -40.0f;
    sp38 = 40.0f;
    D_800986A0 = (s16) GUEST_FIELD(race_racer_at(race_channel), s16 *, 0xc);
    D_800CE688 = (s16) GUEST_FIELD(race_racer_at(race_channel), s16 *, 0xe);
    temp_s0_5 = D_800CE688 + 1;
    D_800CE68A = temp_s0_5;
    if (GUEST_FIELD(race_ranges_addr + (u32)(D_800986A0) * 0x10u, s16 *, 0x2) < temp_s0_5) {
        D_800CE68A = (s16) GUEST_FIELD((GUEST_FIELD(((D_800986A0 * 0x10) + race_ranges_addr), s16 *, 6) * 0x10), s16 *, race_ranges_addr);
    }
    temp_s0_6 = D_800CE688 - 1;
    D_800CE68C = temp_s0_6;
    if (temp_s0_6 < GUEST_FIELD(race_ranges_addr + (u32)(D_800986A0) * 0x10u, s16 *, 0x0)) {
        D_800CE68C = (s16) GUEST_FIELD(((GUEST_FIELD(((D_800986A0 * 0x10) + race_ranges_addr), s16 *, 4) * 0x10) + race_ranges_addr), s16 *, 2);
    }
    temp_t5 = race_point_table;
    D_FLT_800A2BB0 = (f32) (GUEST_FIELD(temp_t5 + (D_800CE688 * 0x10), f32 *, 0) - GUEST_FIELD(temp_t5 + (D_800CE68C * 0x10), f32 *, 0));
    temp_t0 = race_point_table;
    D_FLT_800A2BB8 = (f32) (GUEST_FIELD((temp_t0 + (D_800CE688 * 0x10)), f32 *, 4) - GUEST_FIELD((temp_t0 + (D_800CE68C * 0x10)), f32 *, 4));
    temp_f18_3 = D_FLT_800A2BB0;
    temp_f8_3 = D_FLT_800A2BB8;
    D_FLT_800CE798 = func_80075720((temp_f18_3 * temp_f18_3) + (temp_f8_3 * temp_f8_3));
    temp_t5_2 = race_point_table;
    D_FLT_800A2BB0 = (f32) (GUEST_FIELD(temp_t5_2 + (D_800CE68A * 0x10), f32 *, 0) - GUEST_FIELD(temp_t5_2 + (D_800CE688 * 0x10), f32 *, 0));
    temp_t0_2 = race_point_table;
    D_FLT_800A2BB8 = (f32) (GUEST_FIELD((temp_t0_2 + (D_800CE68A * 0x10)), f32 *, 4) - GUEST_FIELD((temp_t0_2 + (D_800CE688 * 0x10)), f32 *, 4));
    temp_f10 = D_FLT_800A2BB0;
    temp_f18_4 = D_FLT_800A2BB8;
    D_FLT_800CE790 = (f32) (func_80075720((temp_f10 * temp_f10) + (temp_f18_4 * temp_f18_4)) + D_FLT_800CE798);
    D_FLT_800CE788 = (f32) (GUEST_FIELD(race_racer_at(race_channel), f32 *, 0x14) + D_FLT_800CE798);
    D_800986D8 = 1;
    if (race_field_size > 0) {
        do {
            D_80098730 = GUEST_FIELD(race_racer_at(D_800986D8), s16 *, 0xe);
            if ((D_800986D8 != race_channel) && ((temp_t1_5 = D_80098730, (temp_t1_5 == D_800CE68C)) || (temp_t1_5 == D_800CE688) || (temp_t1_5 == D_800CE68A))) {
                if (D_80098730 == D_800CE68C) {
                    D_FLT_800CE7A0 = GUEST_FIELD(race_racer_at(D_800986D8), f32 *, 0x14) - D_FLT_800CE788;
                }
                if (D_80098730 == D_800CE688) {
                    D_FLT_800CE7A0 = (f32) ((GUEST_FIELD(race_racer_at(D_800986D8), f32 *, 0x14) + D_FLT_800CE798) - D_FLT_800CE788);
                }
                if (D_80098730 == D_800CE68A) {
                    D_FLT_800CE7A0 = (f32) ((GUEST_FIELD(race_racer_at(D_800986D8), f32 *, 0x14) + D_FLT_800CE790) - D_FLT_800CE788);
                }
                temp_f6_2 = (f64) D_FLT_800CE7A0;
                if ((temp_f6_2 >= -5.0) && (temp_f6_2 <= 5.0)) {
                    temp_f4_2 = GUEST_FIELD(race_racer_at(race_channel), f32 *, 0x18) - GUEST_FIELD(race_racer_at(D_800986D8), f32 *, 0x18);
                    D_FLT_800CE7A0 = temp_f4_2;
                    if (temp_f4_2 >= 0.0f) {
                        if (D_FLT_800CE7A0 < sp38) {
                            sp38 = D_FLT_800CE7A0;
                        }
                    } else if (sp3C < D_FLT_800CE7A0) {
                        sp3C = D_FLT_800CE7A0;
                    }
                }
            }
            temp_t8_2 = D_800986D8 + 1;
            D_800986D8 = temp_t8_2;
        } while (race_field_size >= temp_t8_2);
    }
    D_FLT_80098EF0 = GUEST_FIELD(race_vehicle_at(update_vehicle_index), f32 *, 0x6c);
    D_FLT_80099190 = GUEST_FIELD(race_vehicle_at(update_vehicle_index), f32 *, 0x74);
    D_800986D8 = 0;
    if ((((s32) GUEST_FIELD(race_vehicle_at(update_vehicle_index), s32 *, 0x90) >> 4) + 6) > 0) {
        do {
            D_800986C8 = 1;
            if (race_field_size > 0) {
loop_89:
                temp_t5_3 = D_800986C8;
                if ((temp_t5_3 != race_channel) && (GUEST_FIELD(race_racer_at(temp_t5_3), s16 *, 0xe) == D_800CE688) && (D_8009869C = race_body_map[D_800986C8], D_FLT_800A2BBC = D_FLT_80098EF0 - GUEST_FIELD(race_vehicle_at(D_8009869C), f32 *, 0x6c), D_FLT_800A2BC4 = D_FLT_80099190 - GUEST_FIELD(race_vehicle_at(D_8009869C), f32 *, 0x74), (((D_FLT_800A2BBC * D_FLT_80098EF0) + (D_FLT_800A2BC4 * D_FLT_80099190)) >= 0.0f))) {
                    temp_f10_2 = D_FLT_800A2BBC;
                    temp_f4_3 = D_FLT_800A2BC4;
                    D_FLT_800CE790 = func_80075720((temp_f10_2 * temp_f10_2) + (temp_f4_3 * temp_f4_3));
                    if ((f64) D_FLT_800CE790 == 0.0) {
                        D_FLT_800CE790 = (f32) D_FLT_8008DD98;
                    }
                    D_FLT_8009884C = (f32) ((f64) (GUEST_FIELD(race_vehicle_at(D_8009869C), f32 *, 0x14) - GUEST_FIELD(race_vehicle_at(update_vehicle_index), f32 *, 0x14)) * D_DBL_8008DDA0);
                    D_FLT_800988D8 = (f32) ((f64) (GUEST_FIELD(race_vehicle_at(D_8009869C), f32 *, 0x1C) - GUEST_FIELD(race_vehicle_at(update_vehicle_index), f32 *, 0x1C)) * D_DBL_8008DDA8);
                    temp_f16_2 = D_FLT_8009884C;
                    temp_f10_3 = D_FLT_800988D8;
                    D_FLT_800CE7A0 = func_80075720((temp_f16_2 * temp_f16_2) + (temp_f10_3 * temp_f10_3));
                    D_FLT_800CE798 = (f32) (GUEST_FIELD(race_racer_at(D_800986C8), f32 *, 0x18) - sp40);
                    D_FLT_800CE788 = (f32) (GUEST_FIELD(race_racer_at(D_800986C8), f32 *, 0x18) - GUEST_FIELD(race_racer_at(race_channel), f32 *, 0x18));
                    temp_f6_3 = D_FLT_800CE7A0;
                    if (((f64) temp_f6_3 < 7.0) || ((temp_f4_4 = (temp_f6_3 * temp_f6_3) / D_FLT_800CE790, D_FLT_800CE790 = temp_f4_4, ((f64) temp_f4_4 < D_DBL_8008DDB0)) && (((temp_f6_4 = D_FLT_800CE798, (temp_f6_4 < 4.0f)) && (temp_f6_4 > -4.0f)) || ((temp_f4_5 = D_FLT_800CE788, (temp_f4_5 < 4.0f)) && (temp_f4_5 > -4.0f))))) {
                        D_FLT_800A2BBC = (f32) (4.0f / GUEST_FIELD(((race_circuit * 4) + 0x80090000), f32 *, -0x6C54));
                        D_FLT_800A2BD4 = (f32) ((f64) GUEST_FIELD((race_point_table + (D_800CE688 * 0x10)), s16 *, 8) * 0.5);
                        if (D_FLT_800CE798 >= 0.0f) {
                            if ((D_FLT_800A2BBC < (D_FLT_800A2BD4 - GUEST_FIELD(race_racer_at(D_800986C8), f32 *, 0x18))) && ((f64) sp3C < ((f64) D_FLT_800CE788 * 1.25))) {
                                sp40 = (GUEST_FIELD(race_racer_at(D_800986C8), f32 *, 0x18) + D_FLT_800A2BBC) / D_FLT_800A2BD4;
                            } else {
                                sp40 = (GUEST_FIELD(race_racer_at(D_800986C8), f32 *, 0x18) - D_FLT_800A2BBC) / D_FLT_800A2BD4;
                            }
                        } else if ((D_FLT_800A2BBC < (GUEST_FIELD(race_racer_at(D_800986C8), f32 *, 0x18) + D_FLT_800A2BD4)) && ((f64) sp38 < ((f64) D_FLT_800CE788 * 1.25))) {
                            sp40 = (GUEST_FIELD(race_racer_at(D_800986C8), f32 *, 0x18) - D_FLT_800A2BBC) / D_FLT_800A2BD4;
                        } else {
                            sp40 = (GUEST_FIELD(race_racer_at(D_800986C8), f32 *, 0x18) + D_FLT_800A2BBC) / D_FLT_800A2BD4;
                        }
                        sp46 = GUEST_FIELD(((race_difficulty * 0xC) + (race_circuit * 2) + 0x80090000), s16 *, -0x6C9C);
                        if (GUEST_FIELD(race_racer_at(D_800986C8), s16 *, 0x50) == 0) {
                            temp_t9_2 = (u32)race_racer_at(D_800986C8);
                            GUEST_FIELD(temp_t9_2, s16 *, 0x2E) = (s16) (GUEST_FIELD(temp_t9_2, s16 *, 0x2E) - 1);
                        }
                        temp_t8_3 = (u32)race_racer_at(race_channel);
                        GUEST_FIELD(temp_t8_3, s16 *, 0x2E) = (s16) (GUEST_FIELD(temp_t8_3, s16 *, 0x2E) + 2);
                    }
                    if ((D_800CE6B4 != 4) && (GUEST_FIELD(race_racer_at(race_channel), s16 *, 0xE) != D_800CE688) && (temp_t7_3 = D_800986C8, (GUEST_FIELD(race_racer_at(temp_t7_3), s16 *, 2) == 0)) && (GUEST_FIELD(race_vehicle_at(race_body_map[temp_t7_3]), s16 *, 0xe) < 5) && (D_800CE6A4 < 3)) {
                        if (D_800CE6A4 == 1) {
                            D_80098830 = 0x40;
                        } else if (D_800986C8 == 1) {
                            D_80098830 = 0;
                        } else {
                            D_80098830 = 0x80;
                        }
                        temp_f4_6 = (f64) D_FLT_800CE790;
                        if ((temp_f4_6 > 0.25) && (temp_f4_6 < 6.0)) {
                            temp_t3_3 = (u32)race_racer_at(D_800986C8);
                            GUEST_FIELD(temp_t3_3, s16 *, 0x80) = (s16) (GUEST_FIELD(temp_t3_3, s16 *, 0x80) - 1);
                            if (GUEST_FIELD(race_racer_at(D_800986C8), s16 *, 0x80) < 0) {
                                GUEST_FIELD(race_racer_at(D_800986C8), s16 *, 0x80) = 0xA0;
                                func_80066F84(0x11, 0.93f, 0x7FFF, D_80098830, 0);
                            }
                        } else if (((f64) D_FLT_800CE790 < 10.0) || ((temp_f4_7 = (f64) D_FLT_800CE7A0, (temp_f4_7 > 4.0)) && (temp_f4_7 < 20.0))) {
                            temp_t3_4 = (u32)race_racer_at(D_800986C8);
                            GUEST_FIELD(temp_t3_4, s16 *, 0x80) = (s16) (GUEST_FIELD(temp_t3_4, s16 *, 0x80) - 1);
                            if (GUEST_FIELD(race_racer_at(D_800986C8), s16 *, 0x80) < 0) {
                                GUEST_FIELD(race_racer_at(D_800986C8), s16 *, 0x80) = 0xA0;
                                func_80066F84(0x10, 0.5f, 0x7FFF, D_80098830, 0);
                            }
                        }
                    } else if ((D_800CE6B4 != 4) && (D_800CE6A4 < 3)) {
                        temp_t9_3 = D_800986C8;
                        if ((GUEST_FIELD(race_vehicle_at(race_body_map[temp_t9_3]), s16 *, 0xe) < 5) && (D_FLT_800CE790 > 520.0f)) {
                            temp_f16_3 = D_FLT_800CE7A0;
                            if ((D_FLT_8008DDB8 < temp_f16_3) && (temp_f16_3 < D_FLT_8008DDBC) && (GUEST_FIELD(race_racer_at(race_channel), s16 *, 0xe) != D_800CE688)) {
                                GUEST_FIELD(race_racer_at(temp_t9_3), s16 *, 0x80) = (s16) (GUEST_FIELD(race_racer_at(temp_t9_3), s16 *, 0x80) - 0x1E);
                                if (GUEST_FIELD(race_racer_at(D_800986C8), s16 *, 0x80) < 0xA) {
                                    if (D_800CE6A4 == 1) {
                                        D_80098830 = 0x40;
                                    } else if (D_800986C8 == 1) {
                                        D_80098830 = 0;
                                    } else {
                                        D_80098830 = 0x80;
                                    }
                                    GUEST_FIELD(race_racer_at(D_800986C8), s16 *, 0x80) = 0xA0;
                                    func_80066F84(0x14, 0.5f, 0x7FFF, D_80098830, 0);
                                }
                            }
                        }
                    }
                    D_800986D8 = 0x64;
                } else {
                    temp_t2_2 = D_800986C8 + 1;
                    D_800986C8 = temp_t2_2;
                    if (race_field_size >= temp_t2_2) {
                        goto loop_89;
                    }
                }
            }
            if (D_800CE7A8 == 0) {
                temp_t9_4 = D_800CE688 + 1;
                D_800CE688 = temp_t9_4;
                if (GUEST_FIELD(race_ranges_addr + (u32)(D_800986A0) * 0x10u, s16 *, 0x2) < temp_t9_4) {
                    D_800CE688 = (s16) GUEST_FIELD((GUEST_FIELD(((D_800986A0 * 0x10) + race_ranges_addr), s16 *, 6) * 0x10), s16 *, race_ranges_addr);
                }
            } else {
                temp_t0_3 = D_800CE688 - 1;
                D_800CE688 = temp_t0_3;
                if (temp_t0_3 < GUEST_FIELD(race_ranges_addr + (u32)(D_800986A0) * 0x10u, s16 *, 0x0)) {
                    D_800CE688 = (s16) GUEST_FIELD(((GUEST_FIELD(((D_800986A0 * 0x10) + race_ranges_addr), s16 *, 4) * 0x10) + race_ranges_addr), s16 *, 2);
                }
            }
            temp_t7_2 = D_800986D8 + 1;
            D_800986D8 = temp_t7_2;
        } while (temp_t7_2 < (((s32) GUEST_FIELD(race_vehicle_at(update_vehicle_index), s32 *, 0x90) >> 4) + 6));
    }
    D_FLT_800988E4 = (f32) GUEST_FIELD(race_vehicle_at(update_vehicle_index), f32 *, 0x40);
    D_FLT_80098CD0 = (f32) GUEST_FIELD(race_vehicle_at(update_vehicle_index), f32 *, 0x44);
    D_FLT_80098E58 = (f32) ((f64) GUEST_FIELD(race_vehicle_at(update_vehicle_index), f32 *, 0x14) * D_DBL_8008DDC0);
    D_FLT_80098EC0 = (f32) ((f64) GUEST_FIELD(race_vehicle_at(update_vehicle_index), f32 *, 0x1c) * D_DBL_8008DDC8);
    D_800986A0 = (s16) GUEST_FIELD(race_racer_at(race_channel), s16 *, 0xc);
    D_800CE688 = (s16) GUEST_FIELD(race_racer_at(race_channel), s16 *, 0xe);
    D_FLT_800A2BB0 = (f32) (GUEST_FIELD(race_point_table + (D_800CE688 * 0x10), f32 *, 0) - D_FLT_80098E58);
    D_FLT_800A2BB8 = (f32) (GUEST_FIELD((race_point_table + (D_800CE688 * 0x10)), f32 *, 4) - D_FLT_80098EC0);
    sp44 = 0;
    temp_f6_5 = D_FLT_800A2BB0;
    temp_f10_4 = D_FLT_800A2BB8;
    temp_f0 = func_80075720((temp_f6_5 * temp_f6_5) + (temp_f10_4 * temp_f10_4));
    D_FLT_800CE7A0 = temp_f0;
    if ((f32) (GUEST_FIELD((race_point_table + (D_800CE688 * 0x10)), s16 *, 8) + 0xA) < temp_f0) {
        temp_t6 = D_800986A0 * 0x10;
        temp_t3_5 = GUEST_FIELD((temp_t6 + race_ranges_addr), s16 *, 8);
        D_8009870A = temp_t3_5;
        if ((temp_t3_5 >= 0) && ((D_800CE688 - GUEST_FIELD(temp_t6, s16 *, race_ranges_addr)) < 0x1E)) {
            D_FLT_800CE798 = (f32) D_FLT_800CE7A0;
            D_800CE68A = -1;
            temp_t8_4 = D_8009870A * 0x10;
            if (GUEST_FIELD((temp_t8_4 + race_ranges_addr), s16 *, 2) < (GUEST_FIELD(temp_t8_4, s16 *, race_ranges_addr) + 0x1E)) {
                D_80098830 = (s16) GUEST_FIELD(race_ranges_addr + (u32)(D_8009870A) * 0x10u, s16 *, 0x2);
            } else {
                D_80098830 = (s16) (GUEST_FIELD(race_ranges_addr + (u32)(D_8009870A) * 0x10u, s16 *, 0x0) + 0x1E);
            }
            temp_t7_4 = GUEST_FIELD(race_ranges_addr + (u32)(D_8009870A) * 0x10u, s16 *, 0x0);
            D_800CE688 = temp_t7_4;
            if (temp_t7_4 < D_80098830) {
                do {
                    D_FLT_8009884C = (f32) (D_FLT_80098E58 - GUEST_FIELD(race_point_table + (D_800CE688 * 0x10), f32 *, 0));
                    D_FLT_800988D8 = (f32) (D_FLT_80098EC0 - GUEST_FIELD((race_point_table + (D_800CE688 * 0x10)), f32 *, 4));
                    temp_f8_4 = D_FLT_8009884C;
                    temp_f18_5 = D_FLT_800988D8;
                    D_FLT_800CE790 = func_80075720((temp_f8_4 * temp_f8_4) + (temp_f18_5 * temp_f18_5));
                    if (D_FLT_800CE790 < D_FLT_800CE798) {
                        D_FLT_800CE798 = (f32) D_FLT_800CE790;
                        D_800CE68A = (s16) D_800CE688;
                    }
                    temp_t1_6 = D_800CE688 + 1;
                    D_800CE688 = temp_t1_6;
                } while (temp_t1_6 < D_80098830);
            }
            if (D_800CE68A < 0) {
                D_800CE688 = (s16) GUEST_FIELD(race_racer_at(race_channel), s16 *, 0xe);
            } else {
                temp_s0_7 = D_800CE68A - 2;
                D_800CE68A = temp_s0_7;
                if (temp_s0_7 < GUEST_FIELD(race_ranges_addr + (u32)(D_8009870A) * 0x10u, s16 *, 0x0)) {
                    D_800CE68A = (s16) GUEST_FIELD(race_ranges_addr + (u32)(D_8009870A) * 0x10u, s16 *, 0x0);
                }
                D_800CE688 = (s16) D_800CE68A;
                sp46 = 0;
                D_800986A0 = (s16) D_8009870A;
                sp44 += 1;
                GUEST_FIELD(race_vehicle_at(update_vehicle_index), s16 *, 0xaa) = 0x32;
            }
        } else {
            temp_t5_4 = (D_800986A0 * 0x10) + race_ranges_addr;
            temp_t3_6 = GUEST_FIELD(temp_t5_4, s16 *, 0xA);
            D_8009870A = temp_t3_6;
            if ((temp_t3_6 >= 0) && ((GUEST_FIELD(temp_t5_4, s16 *, 2) - D_800CE688) < 0x1E)) {
                D_FLT_800CE798 = (f32) D_FLT_800CE7A0;
                D_800CE68A = -1;
                temp_t8_5 = D_8009870A * 0x10;
                if ((GUEST_FIELD((temp_t8_5 + race_ranges_addr), s16 *, 2) - 0x1E) < GUEST_FIELD(temp_t8_5, s16 *, race_ranges_addr)) {
                    D_80098830 = (s16) GUEST_FIELD(race_ranges_addr + (u32)(D_8009870A) * 0x10u, s16 *, 0x0);
                } else {
                    D_80098830 = (s16) (GUEST_FIELD(race_ranges_addr + (u32)(D_8009870A) * 0x10u, s16 *, 0x2) - 0x1E);
                }
                temp_t7_5 = GUEST_FIELD(race_ranges_addr + (u32)(D_8009870A) * 0x10u, s16 *, 0x2);
                D_800CE688 = temp_t7_5;
                if (D_80098830 < temp_t7_5) {
                    do {
                        D_FLT_8009884C = (f32) (D_FLT_80098E58 - GUEST_FIELD(race_point_table + (D_800CE688 * 0x10), f32 *, 0));
                        D_FLT_800988D8 = (f32) (D_FLT_80098EC0 - GUEST_FIELD((race_point_table + (D_800CE688 * 0x10)), f32 *, 4));
                        temp_f4_8 = D_FLT_8009884C;
                        temp_f16_4 = D_FLT_800988D8;
                        D_FLT_800CE790 = func_80075720((temp_f4_8 * temp_f4_8) + (temp_f16_4 * temp_f16_4));
                        if (D_FLT_800CE790 < D_FLT_800CE798) {
                            D_FLT_800CE798 = (f32) D_FLT_800CE790;
                            D_800CE68A = (s16) D_800CE688;
                        }
                        temp_t1_7 = D_800CE688 - 1;
                        D_800CE688 = temp_t1_7;
                    } while (D_80098830 < temp_t1_7);
                }
                if (D_800CE68A < 0) {
                    D_800CE688 = (s16) GUEST_FIELD(race_racer_at(race_channel), s16 *, 0xe);
                } else {
                    temp_s0_8 = D_800CE68A + 2;
                    D_800CE68A = temp_s0_8;
                    if (GUEST_FIELD(race_ranges_addr + (u32)(D_8009870A) * 0x10u, s16 *, 0x2) < temp_s0_8) {
                        D_800CE68A = (s16) GUEST_FIELD(race_ranges_addr + (u32)(D_8009870A) * 0x10u, s16 *, 0x2);
                    }
                    D_800CE688 = (s16) D_800CE68A;
                    sp46 = 0;
                    D_800986A0 = (s16) D_8009870A;
                    sp44 += 1;
                    GUEST_FIELD(race_vehicle_at(update_vehicle_index), s16 *, 0xaa) = 0x32;
                }
            }
        }
    }
    if (D_800CE7A8 == 0) {
        temp_s0_9 = D_800CE688 + sp46;
        D_800CE688 = temp_s0_9;
        if (GUEST_FIELD(race_ranges_addr + (u32)(D_800986A0) * 0x10u, s16 *, 0x2) < temp_s0_9) {
            temp_t9_5 = (D_800986A0 * 0x10) + race_ranges_addr;
            D_800CE688 = (s16) (((D_800CE688 - GUEST_FIELD(temp_t9_5, s16 *, 2)) + GUEST_FIELD((GUEST_FIELD(temp_t9_5, s16 *, 6) * 0x10), s16 *, race_ranges_addr)) - 1);
            D_800986A0 = (s16) GUEST_FIELD(race_ranges_addr + (u32)(D_800986A0) * 0x10u, s16 *, 0x6);
        }
    } else {
        temp_s0_10 = D_800CE688 - sp46;
        D_800CE688 = temp_s0_10;
        if (temp_s0_10 < GUEST_FIELD(race_ranges_addr + (u32)(D_800986A0) * 0x10u, s16 *, 0x0)) {
            temp_t7_6 = D_800986A0 * 0x10;
            D_800CE688 = (s16) ((D_800CE688 - GUEST_FIELD(temp_t7_6, s16 *, race_ranges_addr)) + GUEST_FIELD(((GUEST_FIELD((temp_t7_6 + race_ranges_addr), s16 *, 4) * 0x10) + race_ranges_addr), s16 *, 2) + 1);
            D_800986A0 = (s16) GUEST_FIELD(race_ranges_addr + (u32)(D_800986A0) * 0x10u, s16 *, 0x4);
        }
    }
    temp_s0_11 = D_800CE688 + 1;
    D_800CE68A = temp_s0_11;
    if (GUEST_FIELD(race_ranges_addr + (u32)(D_800986A0) * 0x10u, s16 *, 0x2) < temp_s0_11) {
        D_800CE68A = (s16) GUEST_FIELD((GUEST_FIELD(((D_800986A0 * 0x10) + race_ranges_addr), s16 *, 6) * 0x10), s16 *, race_ranges_addr);
    }
    temp_s0_12 = D_800CE688 - 1;
    D_800CE68C = temp_s0_12;
    if (temp_s0_12 < GUEST_FIELD(race_ranges_addr + (u32)(D_800986A0) * 0x10u, s16 *, 0x0)) {
        D_800CE68C = (s16) GUEST_FIELD(((GUEST_FIELD(((D_800986A0 * 0x10) + race_ranges_addr), s16 *, 4) * 0x10) + race_ranges_addr), s16 *, 2);
    }
    temp_t5_5 = race_point_table;
    D_FLT_800A2BB0 = (f32) (GUEST_FIELD(temp_t5_5 + (D_800CE68A * 0x10), f32 *, 0) - GUEST_FIELD(temp_t5_5 + (D_800CE68C * 0x10), f32 *, 0));
    temp_t4 = race_point_table;
    D_FLT_800A2BB8 = (f32) (GUEST_FIELD((temp_t4 + (D_800CE68A * 0x10)), f32 *, 4) - GUEST_FIELD((temp_t4 + (D_800CE68C * 0x10)), f32 *, 4));
    temp_f16_5 = D_FLT_800A2BB0;
    temp_f8_5 = D_FLT_800A2BB8;
    D_FLT_800CE790 = (f32) (1.0f / func_80075720((temp_f16_5 * temp_f16_5) + (temp_f8_5 * temp_f8_5)));
    D_FLT_800A2BB0 = (f32) (D_FLT_800A2BB0 * D_FLT_800CE790);
    D_FLT_800A2BB8 = (f32) (D_FLT_800A2BB8 * D_FLT_800CE790);
    sp40 = (f32) ((f64) sp40 * ((f64) GUEST_FIELD((race_point_table + (D_800CE688 * 0x10)), s16 *, 8) * 0.5));
    D_FLT_800CE7A0 = (f32) (GUEST_FIELD(race_racer_at(race_channel), f32 *, 0x18) - sp40);
    temp_f16_6 = (f64) sp38;
    if ((temp_f16_6 < 6.0) && ((temp_f16_6 * 0.25) < (f64) D_FLT_800CE7A0)) {
        sp40 = (f32) ((f64) sp40 + ((f64) D_FLT_800CE7A0 + 4.0));
    }
    temp_f18_6 = (f64) sp3C;
    if ((temp_f18_6 > -6.0) && ((f64) D_FLT_800CE7A0 < (temp_f18_6 * 0.25))) {
        sp40 = (f32) ((f64) sp40 + ((f64) D_FLT_800CE7A0 - 4.0));
    }
    D_FLT_800CE7A0 = (f32) (GUEST_FIELD(((race_difficulty * 0x18) + (race_circuit * 4) + 0x80090000), f32 *, -0x6BF0) + GUEST_FIELD(race_racer_at(race_channel), f32 *, 0x14));
    if (D_800CE7A8 == 0) {
        D_FLT_8009884C = (f32) (GUEST_FIELD(race_point_table + (D_800CE688 * 0x10), f32 *, 0) + (D_FLT_800A2BB8 * sp40) + (D_FLT_800A2BB0 * D_FLT_800CE7A0));
        D_FLT_800988D8 = (f32) ((GUEST_FIELD((race_point_table + (D_800CE688 * 0x10)), f32 *, 4) - (D_FLT_800A2BB0 * sp40)) + (D_FLT_800A2BB8 * D_FLT_800CE7A0));
    } else {
        D_FLT_8009884C = (f32) ((GUEST_FIELD(race_point_table + (D_800CE688 * 0x10), f32 *, 0) + (D_FLT_800A2BB8 * sp40)) - (D_FLT_800A2BB0 * D_FLT_800CE7A0));
        D_FLT_800988D8 = (f32) ((GUEST_FIELD((race_point_table + (D_800CE688 * 0x10)), f32 *, 4) - (D_FLT_800A2BB0 * sp40)) - (D_FLT_800A2BB8 * D_FLT_800CE7A0));
    }
    D_FLT_800A2BB0 = (f32) (D_FLT_8009884C - D_FLT_80098E58);
    D_FLT_800A2BB8 = (f32) (D_FLT_800988D8 - D_FLT_80098EC0);
    temp_f6_6 = D_FLT_800A2BB0;
    temp_f18_7 = D_FLT_800A2BB8;
    D_FLT_800CE790 = (f32) (1.0f / func_80075720((temp_f6_6 * temp_f6_6) + (temp_f18_7 * temp_f18_7)));
    D_FLT_800A2BB0 = (f32) (D_FLT_800A2BB0 * D_FLT_800CE790);
    D_FLT_800A2BB8 = (f32) (D_FLT_800A2BB8 * D_FLT_800CE790);
    temp_t9_6 = (u32)race_racer_at(race_channel);
    if ((GUEST_FIELD(temp_t9_6, s16 *, 0x30) != 0) || ((GUEST_FIELD(temp_t9_6, s16 *, 0x2E) < 0) && ((f64) GUEST_FIELD(race_checkpoints_addr, f32 *, 0x58) > 12.0))) {
        if (GUEST_FIELD(race_racer_at(race_channel), s16 *, 0x30) == 0) {
            GUEST_FIELD(race_racer_at(race_channel), s16 *, 0x30) = (s16) GUEST_FIELD(((race_difficulty * 2) + 0x80090000), s16 *, -0x6BF8);
            temp_t1_8 = (u32)race_racer_at(race_channel);
            GUEST_FIELD(temp_t1_8, s16 *, 0x2E) = (s16) ((GUEST_FIELD(temp_t1_8, s16 *, 4) * 0x10) + GUEST_FIELD(((race_difficulty * 2) + 0x80090000), s16 *, -0x6BF4));
        }
        D_FLT_800CE788 = (f32) ((f64) GUEST_FIELD(((GUEST_FIELD(race_racer_at(race_channel), s16 *, 0x34) * 4) + 0x80090000), f32 *, -0x6C3C) * D_DBL_8008DDD0);
        D_FLT_800CE7C0 = func_80075730(D_FLT_800CE788);
        D_FLT_800CE7C8 = func_800758F0(D_FLT_800CE788);
        D_FLT_800988E4 = (f32) D_FLT_800A2BB0;
        D_FLT_80098CD0 = (f32) D_FLT_800A2BB8;
        D_FLT_800A2BB8 = (f32) ((D_FLT_800A2BB8 * D_FLT_800CE7C8) + (D_FLT_800A2BB0 * D_FLT_800CE7C0));
        D_FLT_800A2BB0 = (f32) ((D_FLT_800A2BB0 * D_FLT_800CE7C8) - (D_FLT_800A2BB8 * D_FLT_800CE7C0));
    }
    D_FLT_800CE7C8 = (f32) ((D_FLT_800988E4 * D_FLT_800A2BB0) + (D_FLT_80098CD0 * D_FLT_800A2BB8));
    if ((sp44 == 0) && (D_FLT_800CE7C8 < 0.0f)) {
        if (GUEST_FIELD(race_vehicle_at(update_vehicle_index), s32 *, 0x90) >= 0x51) {
            temp_t0_4 = (u32)race_vehicle_at(update_vehicle_index);
            GUEST_FIELD(temp_t0_4, s16 *, 0xAA) = (s16) (GUEST_FIELD(temp_t0_4, s16 *, 0xAA) - 0xA);
            if (GUEST_FIELD(race_vehicle_at(update_vehicle_index), s16 *, 0xaa) < 0) {
                GUEST_FIELD(race_vehicle_at(update_vehicle_index), s16 *, 0xaa) = 0;
            }
            func_80029DCC();
            GUEST_FIELD(race_vehicle_at(update_vehicle_index), f32 *, 0xa0) = 8.0f;
        } else {
            func_8002A070();
            if (GUEST_FIELD(race_vehicle_at(update_vehicle_index), s32 *, 0x90) < 0x3C) {
                temp_t7_7 = (u32)race_vehicle_at(update_vehicle_index);
                GUEST_FIELD(temp_t7_7, s16 *, 0xAA) = (s16) (GUEST_FIELD(temp_t7_7, s16 *, 0xAA) + 0xA);
                {
                    s16 throttle_candidate = GUEST_FIELD(race_vehicle_at(update_vehicle_index), s16 *, 0xaa);
                    u32 cap = lambo_ai_maneuver_cap_query();
                    if (!((s64) throttle_candidate < (s64) (cap + 1u))) {
                        GUEST_FIELD(race_vehicle_at(update_vehicle_index), s16 *, 0xaa) = (s16) lambo_ai_maneuver_cap_query();
                    }
                }
            } else {
                temp_t7_8 = (u32)race_vehicle_at(update_vehicle_index);
                GUEST_FIELD(temp_t7_8, s16 *, 0xAA) = (s16) (GUEST_FIELD(temp_t7_8, s16 *, 0xAA) - 0xA);
                if (GUEST_FIELD(race_vehicle_at(update_vehicle_index), s16 *, 0xaa) < 0) {
                    GUEST_FIELD(race_vehicle_at(update_vehicle_index), s16 *, 0xaa) = 0;
                }
            }
        }
        temp_t4_2 = (u32)race_vehicle_at(update_vehicle_index);
        if (((GUEST_FIELD(temp_t4_2, f32 *, 0x40) * GUEST_FIELD(race_checkpoints_addr, f32 *, 0x18)) - (GUEST_FIELD(race_checkpoints_addr, f32 *, 0x14) * GUEST_FIELD(temp_t4_2, f32 *, 0x44))) < 0.0f) {
            steering_work = -0x32;
        } else {
            steering_work = 0x32;
        }
        if (D_800CE7A8 != 0) {
            steering_work = (s16) -steering_work;
        }
    } else {
        D_FLT_800CE7C0 = (f32) ((D_FLT_800A2BB8 * D_FLT_800988E4) - (D_FLT_800A2BB0 * D_FLT_80098CD0));
        steering_work = (s16) (s32) ((f32) GUEST_FIELD(((race_difficulty * 2) + 0x80090000), s16 *, -0x6BC0) * D_FLT_800CE7C0);
        if (steering_work >= 0) {
            if (steering_work >= 0x24) {
                steering_work = 0x23;
            }
        } else if (steering_work < -0x23) {
            steering_work = -0x23;
        }
    }
    D_80098830 = (s16) (steering_work - GUEST_FIELD(race_vehicle_at(update_vehicle_index), s16 *, 0xb2));
    if (GUEST_FIELD(((race_difficulty * 2) + 0x80090000), s16 *, -0x6E90) < D_80098830) {
        steering_work = (s16) (GUEST_FIELD(((race_difficulty * 2) + 0x80090000), s16 *, -0x6E90) + GUEST_FIELD(race_vehicle_at(update_vehicle_index), s16 *, 0xb2));
    }
    if (D_80098830 < -GUEST_FIELD(((race_difficulty * 2) + 0x80090000), s16 *, -0x6E90)) {
        steering_work = (s16) (GUEST_FIELD(race_vehicle_at(update_vehicle_index), s16 *, 0xb2) - GUEST_FIELD(((race_difficulty * 2) + 0x80090000), s16 *, -0x6E90));
    }
    GUEST_FIELD(race_vehicle_at(update_vehicle_index), s16 *, 0xb2) = (s16) steering_work;
    temp_t3_7 = (u32)race_vehicle_at(update_vehicle_index);
    GUEST_FIELD(temp_t3_7, s16 *, 0xAC) = (s16) (GUEST_FIELD(temp_t3_7, s16 *, 0xAC) & 0x7FFF);
    GUEST_FIELD(race_vehicle_at(update_vehicle_index), s16 *, 0xae) = 0;
    if (GUEST_FIELD(race_racer_at(race_channel), s16 *, 0x2) == 3) {
        if (GUEST_FIELD(race_vehicle_at(update_vehicle_index), s32 *, 0x90) >= 0xC9) {
            func_80029DCC();
            GUEST_FIELD(race_vehicle_at(update_vehicle_index), f32 *, 0xa0) = 12.0f;
        } else {
            func_8002A070();
            if (GUEST_FIELD(race_vehicle_at(update_vehicle_index), s32 *, 0x90) >= 0x65) {
                temp_t4_3 = (u32)race_vehicle_at(update_vehicle_index);
                GUEST_FIELD(temp_t4_3, s16 *, 0xAA) = (s16) (GUEST_FIELD(temp_t4_3, s16 *, 0xAA) - 0xA);
                if (GUEST_FIELD(race_vehicle_at(update_vehicle_index), s16 *, 0xaa) < 0) {
                    GUEST_FIELD(race_vehicle_at(update_vehicle_index), s16 *, 0xaa) = 0;
                }
            } else {
                temp_t8_6 = (u32)race_vehicle_at(update_vehicle_index);
                temp_s0_13 = GUEST_FIELD(temp_t8_6, s16 *, 0xAA) + 0xA;
                GUEST_FIELD(temp_t8_6, s16 *, 0xAA) = temp_s0_13;
                if (GUEST_FIELD(race_racer_at(race_channel), s16 *, 0x44) < temp_s0_13) {
                    GUEST_FIELD(race_vehicle_at(update_vehicle_index), s16 *, 0xaa) = (s16) GUEST_FIELD(race_racer_at(race_channel), s16 *, 0x44);
                }
            }
        }
    } else {
        D_FLT_800CE788 = (f32) ((f64) (GUEST_FIELD(race_checkpoints_addr, f32 *, 0xa0) + GUEST_FIELD(race_checkpoints_addr, f32 *, 0x7c)) * 0.5);
        D_FLT_800CE790 = (f32) ((f64) GUEST_FIELD(race_racer_at(race_channel), f32 *, 0x18) / ((f64) GUEST_FIELD((race_point_table + (GUEST_FIELD(race_checkpoints_addr, s16 *, 0x0) * 0x10)), s16 *, 8) * 0.5));
        if ((f64) D_FLT_800CE788 < 0.0) {
            D_FLT_800CE788 = (f32) -D_FLT_800CE788;
            if ((f64) D_FLT_800CE790 < -0.5) {
                D_FLT_800CE788 = (f32) ((f64) D_FLT_800CE788 * (1.0 - ((f64) D_FLT_800CE790 * D_DBL_8008DDD8)));
            }
        } else if ((f64) D_FLT_800CE790 > 0.5) {
            D_FLT_800CE788 = (f32) ((f64) D_FLT_800CE788 * (1.0 + ((f64) D_FLT_800CE790 * D_DBL_8008DDE0)));
        }
        temp_f10_5 = D_FLT_800CE788 - 65.0f;
        D_FLT_800CE788 = temp_f10_5;
        if ((f64) temp_f10_5 > 0.0) {
            D_FLT_800CE790 = (f32) ((f64) GUEST_FIELD(((race_difficulty * 4) + 0x80090000), f32 *, -0x6BBC) - ((f64) D_FLT_800CE788 * 3.0));
            temp_f10_6 = (f32) GUEST_FIELD(race_vehicle_at(update_vehicle_index), s32 *, 0x90) - D_FLT_800CE790;
            D_FLT_800CE790 = temp_f10_6;
            if (D_DBL_8008DDE8 < (f64) temp_f10_6) {
                temp_t6_2 = (u32)race_racer_at(race_channel);
                if ((GUEST_FIELD(temp_t6_2, s16 *, 0x2E) < 0) || (GUEST_FIELD(temp_t6_2, s16 *, 0x30) != 0)) {
                    if (GUEST_FIELD(race_racer_at(race_channel), s16 *, 0x30) == 0) {
                        GUEST_FIELD(race_racer_at(race_channel), s16 *, 0x30) = (s16) GUEST_FIELD(((race_difficulty * 2) + 0x80090000), s16 *, -0x6BF8);
                        temp_t2_3 = (u32)race_racer_at(race_channel);
                        GUEST_FIELD(temp_t2_3, s16 *, 0x2E) = (s16) ((GUEST_FIELD(temp_t2_3, s16 *, 4) * 0x10) + GUEST_FIELD(((race_difficulty * 2) + 0x80090000), s16 *, -0x6BF4));
                    }
                    func_8002A070();
                } else {
                    GUEST_FIELD(race_vehicle_at(update_vehicle_index), f32 *, 0xa0) = (f32) (((f64) D_FLT_800CE790 - 30.0) * D_DBL_8008DDF0);
                    func_80029DCC();
                }
            } else {
                func_8002A070();
                if (D_DBL_8008DDF8 < (f64) D_FLT_800CE790) {
                    temp_t9_7 = (u32)race_vehicle_at(update_vehicle_index);
                    GUEST_FIELD(temp_t9_7, s16 *, 0xAA) = (s16) (GUEST_FIELD(temp_t9_7, s16 *, 0xAA) - 0xA);
                    if (GUEST_FIELD(race_vehicle_at(update_vehicle_index), s16 *, 0xaa) < 0) {
                        GUEST_FIELD(race_vehicle_at(update_vehicle_index), s16 *, 0xaa) = 0;
                    }
                } else if ((GUEST_FIELD(race_racer_at(race_channel), s16 *, 0x2) != 1) || (GUEST_FIELD(race_vehicle_at(update_vehicle_index), s16 *, 0xe) < 5)) {
                    temp_t3_8 = (u32)race_vehicle_at(update_vehicle_index);
                    temp_s0_14 = GUEST_FIELD(temp_t3_8, s16 *, 0xAA) + 0xA;
                    GUEST_FIELD(temp_t3_8, s16 *, 0xAA) = temp_s0_14;
                    if (GUEST_FIELD(race_racer_at(race_channel), s16 *, 0x44) < temp_s0_14) {
                        GUEST_FIELD(race_vehicle_at(update_vehicle_index), s16 *, 0xaa) = (s16) GUEST_FIELD(race_racer_at(race_channel), s16 *, 0x44);
                    }
                } else {
                    temp_t1_9 = (u32)race_vehicle_at(update_vehicle_index);
                    GUEST_FIELD(temp_t1_9, s16 *, 0xAA) = (s16) (GUEST_FIELD(temp_t1_9, s16 *, 0xAA) + 0xA);
                    if (GUEST_FIELD(race_vehicle_at(update_vehicle_index), s16 *, 0xaa) >= 0x33) {
                        GUEST_FIELD(race_vehicle_at(update_vehicle_index), s16 *, 0xaa) = 0x32;
                    }
                }
            }
        } else {
            func_8002A070();
            if ((GUEST_FIELD(race_racer_at(race_channel), s16 *, 0x2) != 1) || (GUEST_FIELD(race_vehicle_at(update_vehicle_index), s16 *, 0xe) < 5)) {
                temp_t3_9 = (u32)race_vehicle_at(update_vehicle_index);
                temp_s0_15 = GUEST_FIELD(temp_t3_9, s16 *, 0xAA) + 0xA;
                GUEST_FIELD(temp_t3_9, s16 *, 0xAA) = temp_s0_15;
                if (GUEST_FIELD(race_racer_at(race_channel), s16 *, 0x44) < temp_s0_15) {
                    GUEST_FIELD(race_vehicle_at(update_vehicle_index), s16 *, 0xaa) = (s16) GUEST_FIELD(race_racer_at(race_channel), s16 *, 0x44);
                }
            } else {
                temp_t1_10 = (u32)race_vehicle_at(update_vehicle_index);
                GUEST_FIELD(temp_t1_10, s16 *, 0xAA) = (s16) (GUEST_FIELD(temp_t1_10, s16 *, 0xAA) + 0xA);
                if (GUEST_FIELD(race_vehicle_at(update_vehicle_index), s16 *, 0xaa) >= 0x33) {
                    GUEST_FIELD(race_vehicle_at(update_vehicle_index), s16 *, 0xaa) = 0x32;
                }
            }
        }
    }
}
