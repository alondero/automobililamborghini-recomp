// The empty functions must stay empty: no call, no memory change.
#include "race_core_parity.h"
using namespace parity;

#define EMPTY(X) \
    X(func_80011F68) X(func_80013198) X(func_800131A0) X(func_80013320)  \
    X(func_800140F8) X(func_80014D48) X(func_800152B4) X(func_800165F4) X(func_80038490) X(func_8003E690)  \
    X(func_8003E6C8) X(func_8003EA2C) X(func_8003EAC8) X(func_8003EB14) X(func_8003EB60) X(func_8003EC14)  \
    X(func_8003EC50) X(func_8003ECCC) X(func_8003ED48) X(func_8003EDC8) X(func_8003EE48) X(func_8003EE88)  \
    X(func_8003EEC8) X(func_8003F2FC) X(func_8003F3D4) X(func_8003F564) X(func_8003F6C4) X(func_8003FD38)  \
    X(func_8003FD6C) X(func_8003FE90) X(func_8003FFB8) X(func_80040040) X(func_80040858) X(func_80040860)  \
    X(func_800414B8) X(func_8004EEC0) X(func_8004EF04) X(func_80064148) X(func_80064FA0) X(func_8006827C)  \
    X(func_80068284) X(func_8006A908) X(func_8006ABC0) X(func_8006ABC8) X(func_8006ABD0) X(func_800746E4)  \
    X(func_800746EC) X(func_800746F4) X(func_800746FC) X(func_8007698C) X(func_80076994) X(func_80077020)  \
    X(func_80077028) X(func_800777E8) X(func_80078FE0) X(func_80079A90)  \
    
#define DECLARE(name) PARITY_BODY(name);
EMPTY(DECLARE)

static std::vector<uint32_t> noise(uint8_t* rdram, Random& random, unsigned) {
    pattern_tables(rdram);
    return {random.next(), random.next(), random.next(), random.next()};
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    int failed = 0;
#define CHECK(name) failed |= COMPARE_BODY(name, base, 8, noise, {});
    EMPTY(CHECK)
    return failed;
}
