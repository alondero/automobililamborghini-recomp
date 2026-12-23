#include "race_world.h"

/* Functions of the original program with no code in them: each is a return and
 * an empty delay slot. No call, branch or stored pointer in the ROM reaches one.
 * They probably held development code that the release build left out.
 * Evidence: docs/track-geometry-source.md. */
#define EMPTY __attribute__((noinline, section(".recomp_patch")))

EMPTY void func_80011F68(void) {}
EMPTY void func_80013198(void) {}
EMPTY void func_800131A0(void) {}
EMPTY void func_80013320(void) {}
EMPTY void func_800140F8(void) {}
EMPTY void func_80014D48(void) {}
EMPTY void func_800152B4(void) {}
EMPTY void func_800165F4(void) {}
EMPTY void func_80038490(void) {}
EMPTY void func_8003E690(void) {}
EMPTY void func_8003E6C8(void) {}
EMPTY void func_8003EA2C(void) {}
EMPTY void func_8003EAC8(void) {}
EMPTY void func_8003EB14(void) {}
EMPTY void func_8003EB60(void) {}
EMPTY void func_8003EC14(void) {}
EMPTY void func_8003EC50(void) {}
EMPTY void func_8003ECCC(void) {}
EMPTY void func_8003ED48(void) {}
EMPTY void func_8003EDC8(void) {}
EMPTY void func_8003EE48(void) {}
EMPTY void func_8003EE88(void) {}
EMPTY void func_8003EEC8(void) {}
EMPTY void func_8003F2FC(void) {}
EMPTY void func_8003F3D4(void) {}
EMPTY void func_8003F564(void) {}
EMPTY void func_8003F6C4(void) {}
EMPTY void func_8003FD38(void) {}
EMPTY void func_8003FD6C(void) {}
EMPTY void func_8003FE90(void) {}
EMPTY void func_8003FFB8(void) {}
EMPTY void func_80040040(void) {}
EMPTY void func_80040858(void) {}
EMPTY void func_80040860(void) {}
EMPTY void func_800414B8(void) {}
EMPTY void func_8004EEC0(void) {}
EMPTY void func_8004EF04(void) {}
EMPTY void func_80064148(void) {}
EMPTY void func_80064FA0(void) {}
EMPTY void func_8006827C(void) {}
EMPTY void func_80068284(void) {}
EMPTY void func_8006A908(void) {}
EMPTY void func_8006ABC0(void) {}
EMPTY void func_8006ABC8(void) {}
EMPTY void func_8006ABD0(void) {}
EMPTY void func_800746E4(void) {}
EMPTY void func_800746EC(void) {}
EMPTY void func_800746F4(void) {}
EMPTY void func_800746FC(void) {}
EMPTY void func_8007698C(void) {}
EMPTY void func_80076994(void) {}
EMPTY void func_80077020(void) {}
EMPTY void func_80077028(void) {}
EMPTY void func_800777E8(void) {}
EMPTY void func_80078FE0(void) {}
EMPTY void func_80079A90(void) {}
