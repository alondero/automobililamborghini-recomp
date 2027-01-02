// USA engine and fuel update parity against its generated ROM oracle.
#include "race_core_parity.h"
using namespace parity;

extern "C" void func_8002622C(uint8_t*, recomp_context*);
extern "C" void func_8002622C_reference(uint8_t*, recomp_context*);

extern "C" void func_80066F84(uint8_t* rdram, recomp_context* ctx) { sound(rdram, ctx); }
// One step for each update and no tuning, which are the original game.
extern "C" void lambo_physics_option(uint8_t*, recomp_context* ctx) { ctx->r2 = 0; }
extern "C" void lambo_physics_publish(uint8_t*, recomp_context*) {}
extern "C" void func_800671F8(uint8_t* rdram, recomp_context* ctx) {
    record("engine voice", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7), stacked(rdram, ctx, 0x10)});
}
extern "C" void func_80067328(uint8_t* rdram, recomp_context* ctx) {
    record("voice echo", rdram, {low(ctx->r4), low(ctx->r5)});
}
extern "C" void func_80014100(uint8_t* rdram, recomp_context* ctx) {
    record("track sector", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7)});
    ctx->r2 = static_cast<gpr>(reply(400));
}
// The physics and movement bodies change the car they are given.
static void nudge(uint8_t* rdram, uint32_t index, uint32_t offset, float by) {
    floating(rdram, vehicle(index) + offset, get_float(rdram, vehicle(index) + offset) + by);
}
extern "C" void func_8001EC1C(uint8_t* rdram, recomp_context* ctx) {
    record("physics", rdram, {low(ctx->r4)});
    nudge(rdram, low(ctx->r4), 0x6c, 3.5f);
    nudge(rdram, low(ctx->r4), 0x74, -2.25f);
}
extern "C" void func_800170C4(uint8_t* rdram, recomp_context* ctx) {
    record("movement", rdram, {low(ctx->r4)});
    half(rdram, vehicle(low(ctx->r4)) + 0xe8, static_cast<int>(reply(12000)) - 6000);
}
extern "C" void func_80010ED4(uint8_t* rdram, recomp_context* ctx) {
    record("field_bc", rdram, {low(ctx->r4)});
    ctx->f0.fl = static_cast<float>(reply(1000)) * 0.5f;
}
extern "C" void func_80037BC0(uint8_t* rdram, recomp_context* ctx) { record("pose", rdram, {low(ctx->r4)}); }
extern "C" void func_80014D50(uint8_t* rdram, recomp_context* ctx) {
    record("attach", rdram, {low(ctx->r4), low(ctx->r5)});
}

static std::vector<uint32_t> configure(uint8_t* rdram, Random& random, unsigned index) {
    const unsigned channel = 1 + index % 16, car = (channel * 5 + index) % 60;
    const uint32_t v = vehicle(car), r = racer(channel);
    pattern_tables(rdram);
    half(rdram, 0x80098398, static_cast<int>(car));
    half(rdram, 0x800ce6aa, static_cast<int>(channel));
    half(rdram, 0x800ce794, random.between(0, 5));
    half(rdram, 0x800ce7b0, random.chance(75));
    half(rdram, 0x80098694, random.between(-45, 45));
    word(rdram, 0x800983b0, random.below(2000));
    half(rdram, 0x800986ae + channel * 2, random.chance(70) ? 0 : 9);

    half(rdram, v + 0x02, static_cast<int>(random.below(20)));
    for (unsigned i = 0; i < 40; ++i) {
        half(rdram, kParts + i * 0x40 + 2, static_cast<int>((i * 7 + 3) % 40));
        half(rdram, kParts + i * 0x40 + 0x18, random.between(-32768, 32767));
    }
    half(rdram, v + 0x0e, static_cast<int>(channel));
    const int category = random.between(0, 7);
    half(rdram, v + 0x12, category);
    floating(rdram, v + 0x14, random.range(-90000.0f, 90000.0f));
    floating(rdram, v + 0x1c, random.range(-90000.0f, 90000.0f));
    const float heading = random.range(-3.2f, 3.2f), speed = random.range(0.0f, 400.0f);
    floating(rdram, v + 0x40, std::sin(heading));
    floating(rdram, v + 0x44, std::cos(heading));
    const float course = random.chance(60) ? heading : random.range(-3.2f, 3.2f);
    floating(rdram, v + 0x6c, std::sin(course) * speed);
    floating(rdram, v + 0x74, std::cos(course) * speed);
    word(rdram, v + 0x90, random.below(330));
    static const float rates[] = {0.0f, 10.0f, 50.0f, 50.5f};
    floating(rdram, v + 0x98, random.chance(25) ? random.pick(rates) : random.range(0.0f, 5000.0f));
    const uint32_t engine = 0x8013e0f0u + static_cast<uint32_t>(category) * 0x34;
    const int idle = get_half(rdram, engine), top = get_half(rdram, engine + 4);
    static const int offsets[] = {-900, -1, 0, 1, 399, 400, 401, 6500};
    half(rdram, v + 0x9e, random.chance(30) ? idle + random.pick(offsets) : random.between(idle, top));
    half(rdram, v + 0xa8, random.chance(20) ? 0 : random.between(0, 6));
    static const int throttles[] = {0, 0, 1, 50, 100, 100};
    half(rdram, v + 0xaa, random.pick(throttles));
    half(rdram, v + 0xae, random.chance(15));
    half(rdram, v + 0xb0, random.chance(30));
    half(rdram, v + 0x5a, static_cast<int>((car + 1) % 64));
    half(rdram, vehicle((car + 1) % 64) + 0x5a, static_cast<int>((car + 2) % 64));
    half(rdram, vehicle((car + 1) % 64) + 0xc0, random.between(0, 255));
    half(rdram, vehicle((car + 1) % 64) + 0xc2, random.between(0, 255));
    for (unsigned w = 0; w < 4; ++w) {
        half(rdram, v + 0xc8 + w * 2, random.between(-500, 6000));
        half(rdram, v + 0xe8 + w * 2, random.between(-6144, 6144));
    }

    half(rdram, r + 0x02, random.pick({0, 0, 0, 1, 2}));
    half(rdram, r + 0x24, random.between(0, 400));
    half(rdram, r + 0x28, random.chance(50));
    half(rdram, r + 0x36, random.between(1, 16));
    floating(rdram, r + 0x4c, random.chance(60) ? 1.0f : random.range(0.7f, 1.3f));
    half(rdram, r + 0x52, 0);
    half(rdram, r + 0x54, random.between(0, 4800));
    half(rdram, r + 0x56, random.between(0, 2));
    static const float tanks[] = {0.0f, 2.0f, 2.0005f, 14.99f, 15.0f, 29.99f, 100.0f};
    floating(rdram, r + 0x58, random.chance(60) ? random.pick(tanks) : random.range(2.0f, 40.0f));
    half(rdram, r + 0x5c, random.between(0, 3));
    half(rdram, r + 0x5e, random.between(0, 33));
    return {};
}

extern "C" void lambo_rival_option(uint8_t*, recomp_context* ctx) { ctx->r2 = 0; }

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    return compare("engine update", func_8002622C, func_8002622C_reference, base, 6400, configure, {});
}
