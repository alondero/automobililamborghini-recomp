// USA race setup parity against its generated ROM oracle.
#include "race_seam_stubs.h"
#include "retail_course.h"
using namespace parity;

extern "C" void boot_pad_apply_calibration(uint8_t*, recomp_context*);
extern "C" void boot_pad_apply_calibration_reference(uint8_t*, recomp_context*);
static int arcade_bonus_seconds;
extern "C" void lambo_arcade_checkpoint_bonus(uint8_t*, recomp_context* ctx) { ctx->r2 = arcade_bonus_seconds; }

constexpr uint32_t kTrack = 0x80251800u;

// The port's grid substitution. The oracle's frozen hook passes the entrant
// and takes the record through the original's stack slots.
static int start_record(uint8_t* rdram, int entrant, int authored) {
    record("start record", rdram, {static_cast<uint32_t>(entrant), static_cast<uint32_t>(authored)});
    return reply(4) == 0 ? static_cast<int>(reply(15)) : authored;
}
extern "C" int lambo_field_start_record(uint8_t* rdram, int entrant, int authored) {
    return start_record(rdram, entrant, authored);
}
extern "C" void lambo_field_grid_slot(uint8_t* rdram, recomp_context* ctx) {
    MEM_H(0x5C, ctx->r29) = static_cast<int16_t>(start_record(rdram, MEM_H(0x5E, ctx->r29), MEM_H(0x5C, ctx->r29)));
}
// The port publishes a changed copy of the track header while it fills the grid.
extern "C" void lambo_field_grid_begin(uint8_t* rdram) {
    record("grid begin", rdram, {});
    constexpr uint32_t copy = kTrack + 0x8000;
    for (uint32_t i = 0; i < 0x400; i += 4) word(rdram, copy + i, get_word(rdram, kTrack + i));
    for (uint32_t i = 0; i < 16; ++i)
        word(rdram, copy + 0x14 + i * 28, get_word(rdram, kTrack + 0x14 + i * 28) + 7);
    word(rdram, 0x80098238, copy);
}
extern "C" void lambo_field_grid_end(uint8_t* rdram) {
    record("grid end", rdram, {});
    word(rdram, 0x80098238, kTrack);
}

template <int Arguments>
static void plain(const char* name, uint8_t* rdram, recomp_context* ctx) {
    std::vector<uint32_t> arguments;
    const gpr registers[] = {ctx->r4, ctx->r5, ctx->r6, ctx->r7};
    for (int i = 0; i < Arguments; ++i)
        arguments.push_back(i < 4 ? low(registers[i]) : stacked(rdram, ctx, i * 4));
    record(name, rdram, arguments);
}
#define SERVICE(symbol, name, arguments) \
    extern "C" void symbol(uint8_t* rdram, recomp_context* ctx) { plain<arguments>(name, rdram, ctx); }
SERVICE(func_80008E08, "load", 3)
SERVICE(func_80011710, "clear objects", 0)
SERVICE(func_80015044, "func_80015044", 0)
SERVICE(func_80065710, "func_80065710", 0)
SERVICE(func_80066F84, "sound", 5)
SERVICE(func_800670BC, "engine sound", 6)
SERVICE(func_800674C0, "music", 3)
SERVICE(func_80067630, "stop music", 0)
SERVICE(func_80067658, "music volume", 1)
SERVICE(func_800676B4, "mute music", 0)
SERVICE(func_80068390, "unpack", 3)
SERVICE(func_80075C60, "video mode", 1)
extern "C" void func_8000637C(uint8_t* rdram, recomp_context*) {
    record("computer models", rdram, {});
    for (uint32_t i = 0; i < 16; ++i) half(rdram, 0x80901000u + i * 2, static_cast<int>((reply(24) + i * 5) % 24));
}
extern "C" void func_80075C30(uint8_t* rdram, recomp_context* ctx) {
    record("random", rdram, {});
    ctx->r2 = address(reply(0x7fffffff) ^ (reply(2) << 31));
}
extern "C" void func_80075730(uint8_t* rdram, recomp_context* ctx) {
    math("sine", rdram, ctx, [](float v) { return std::sin(v); });
}
extern "C" void func_800758F0(uint8_t* rdram, recomp_context* ctx) {
    math("cosine", rdram, ctx, [](float v) { return std::cos(v); });
}
extern "C" void func_80014390(uint8_t* rdram, recomp_context*) {
    record("ground", rdram, {});
    floating(rdram, 0x80098890, static_cast<float>(reply(9000)) * 0.5f);
}
static void spawn(uint8_t* rdram, recomp_context* ctx) {
    const uint32_t object = reply(kVehicleCount);
    for (uint32_t axis = 0; axis < 3; ++axis)
        word(rdram, vehicle(object) + 0x14 + axis * 4, stacked(rdram, ctx, static_cast<int>(0x18 + axis * 4)));
    half(rdram, 0x800b6782, static_cast<int>(object));
    ctx->r2 = static_cast<gpr>(object);
}
extern "C" void func_80011F70(uint8_t* rdram, recomp_context* ctx) {
    plain<12>("add object", rdram, ctx);
    spawn(rdram, ctx);
}
extern "C" void func_80013328(uint8_t* rdram, recomp_context* ctx) {
    plain<13>("add car", rdram, ctx);
    spawn(rdram, ctx);
    float heading;
    const uint32_t raw = stacked(rdram, ctx, 0x30);
    std::memcpy(&heading, &raw, 4);
    floating(rdram, vehicle(low(ctx->r2)) + 0x40, std::sin(heading));
    floating(rdram, vehicle(low(ctx->r2)) + 0x44, std::cos(heading));
}

static std::vector<uint32_t> configure(uint8_t* rdram, Random& random, unsigned index) {
    arcade_bonus_seconds = 0;
    pattern_tables(rdram);
    const int mode = static_cast<int>(index % 6);   // 5 matches no rules
    const int players = random.chance(50) ? 1 : random.between(2, 4);
    half(rdram, 0x800ce6b4, mode);
    half(rdram, 0x800ce6a4, players);
    half(rdram, 0x800ce6ba, random.pick({0, 0, 1, 2, 4}));
    half(rdram, 0x800ce776, random.between(0, 60));
    half(rdram, 0x800ce7a4, random.between(0, 1));
    half(rdram, 0x800ce79c, random.between(0, 1));
    half(rdram, 0x800ce794, random.between(0, 5));
    half(rdram, 0x800ce7a8, random.chance(40));
    half(rdram, 0x800ce7ac, random.pick({0, 1, 6, 16}));
    half(rdram, 0x800ce7b0, random.chance(50));
    half(rdram, 0x800ce7bc, random.chance(50));
    for (uint32_t round = 0; round < 8; ++round) {
        half(rdram, 0x800ce6c0 + round * 2, random.between(0, 5));
        half(rdram, 0x800ce6e0 + round * 2, random.between(1, 9));
        half(rdram, 0x800ce700 + round * 2, random.chance(50));
        half(rdram, 0x800ce720 + round * 2, random.chance(50));
    }
    for (uint32_t i = 0; i < 4; ++i) {
        half(rdram, 0x800ce7e8 + i * 2, random.between(0, 23));
        half(rdram, 0x800ce7f8 + i * 2, random.chance(50));
    }
    for (uint32_t i = 0; i < 32; ++i) half(rdram, 0x80901000u + i * 2, random.between(0, 23));
    for (uint32_t i = 0; i < 32; ++i) half(rdram, 0x80901200u + i * 2, 5);
    for (uint32_t i = 0; i < 0x700; i += 2) half(rdram, 0x800a4100u + i, random.between(0, 59));
    half(rdram, 0x800a2be0, random.pick({0, 40, 100}));

    word(rdram, 0x80000300, index % 3);

    // Track header: section pointers, 16 start records and three sky records.
    for (uint32_t i = 0; i < 0x14; i += 4) word(rdram, kTrack + i, 0x80252000u + i * 0x100);
    for (uint32_t i = 0; i < 16; ++i) {
        const uint32_t start = kTrack + 0x14 + i * 28;
        for (uint32_t axis = 0; axis < 3; ++axis)
            word(rdram, start + axis * 4, static_cast<uint32_t>(random.between(-60000, 60000)));
        word(rdram, start + 12, static_cast<uint32_t>(random.between(-180, 360)));
        half(rdram, start + 16, random.between(0, 900));
        half(rdram, start + 18, random.between(0, 300));
        word(rdram, start + 20, static_cast<uint32_t>(random.between(0, 12)));
        half(rdram, start + 24, random.between(0, 900));
        half(rdram, start + 26, random.between(0, 900));
    }
    for (uint32_t i = 0; i < 3; ++i) {
        const uint32_t sky = kTrack + 472 + i * 28;
        floating(rdram, sky, random.range(-10.0f, 10.0f));
        floating(rdram, sky + 4, random.range(-10.0f, 10.0f));
        for (uint32_t j = 8; j < 28; j += 2) half(rdram, sky + j, random.between(-32768, 32767));
    }
    if (random.chance(5)) half(rdram, 0x80121390u + static_cast<uint32_t>(get_half(rdram, 0x800ce794)) * 160, -1);
    return {};
}

static bool arcade_carryover_bonus(const std::vector<uint8_t>& base) {
    for (unsigned index = 0; index < 3000; ++index) {
        if (index % 6 != 1) continue;
        auto memory = base;
        uint8_t* rdram = memory.data();
        Random random{0x6d2b79f5u ^ (index * 2654435761u + 1u)};
        configure(rdram, random, index);
        if (get_half(rdram, 0x800ce6ba) == 0) continue;
        const int circuit = get_half(rdram, 0x800ce794);
        const int column = get_half(rdram, 0x800ce7a4) * 2;
        const int time_left = get_half(rdram, 0x800ce776);
        const int start = static_cast<int16_t>(get_half(rdram, 0x801212a0 + circuit * 8 + column * 2));
        const int award = static_cast<int16_t>(get_half(rdram, 0x801212d0 + circuit * 0x20 + column * 2));
        arcade_bonus_seconds = 2;
        run(boot_pad_apply_calibration, memory, {}, kNoResult);
        const int expected = static_cast<int16_t>(award + 2 + time_left + start);
        return get_half(rdram, 0x800ce76e) == expected;
    }
    return false;
}

// The port keeps the lap record of a mirrored race, and knows the course once it is loaded.
static bool kept_record(const std::vector<uint8_t>& base) {
    auto memory = base;
    uint8_t* rdram = memory.data();
    Random random{0x6d2b79f5u};
    configure(rdram, random, 2);
    course_loaded_record = 3 * 3600 + 25 * 60 + 45;
    run(boot_pad_apply_calibration, memory, {}, kNoResult);
    course_loaded_record = course_record = -1;
    return get_half(rdram, 0x8009883a) == 3 && get_half(rdram, 0x8009883c) == 25 && get_half(rdram, 0x8009883e) == 45 &&
           get_word(rdram, 0x80098844) == 3 * 3600 + 25 * 60 + 45;
}

extern "C" void lambo_race_grid_place(uint8_t*, recomp_context* ctx) { ctx->r2 = ctx->r4; }

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    if (compare("race setup", boot_pad_apply_calibration, boot_pad_apply_calibration_reference, base, 3000,
                configure, {})) return 1;
    if (!arcade_carryover_bonus(base)) {
        std::cerr << "Arcade later-round carryover did not add the checkpoint bonus\n";
        return 1;
    }
    if (!kept_record(base)) {
        std::cerr << "the port's lap record is not the time to beat\n";
        return 1;
    }
    return 0;
}
