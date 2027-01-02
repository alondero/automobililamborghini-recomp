// USA race camera parity against its generated ROM oracle.
#include "race_seam_stubs.h"
#include "retail_course.h"
using namespace parity;

extern "C" void func_80032450(uint8_t*, recomp_context*);
extern "C" void func_80032450_reference(uint8_t*, recomp_context*);
extern "C" void lambo_field_grid_begin(uint8_t*) { std::abort(); }
extern "C" void lambo_field_grid_end(uint8_t*) { std::abort(); }
extern "C" int lambo_field_start_record(uint8_t*, int, int) { std::abort(); }

extern "C" void func_80066F84(uint8_t* rdram, recomp_context* ctx) { sound(rdram, ctx); }
extern "C" void func_80075720(uint8_t* rdram, recomp_context* ctx) {
    math("square root", rdram, ctx, [](float v) { return std::sqrt(v); });
}
extern "C" void func_80075730(uint8_t* rdram, recomp_context* ctx) {
    math("sine", rdram, ctx, [](float v) { return std::sin(v); });
}
extern "C" void func_800758F0(uint8_t* rdram, recomp_context* ctx) {
    math("cosine", rdram, ctx, [](float v) { return std::cos(v); });
}
extern "C" void func_80037F5C(uint8_t* rdram, recomp_context* ctx) {
    record("bearing", rdram, {ctx->f12.u32l, ctx->f14.u32l});
    float degrees = std::atan2(ctx->f14.fl, ctx->f12.fl) * 57.29578f;
    ctx->f0.fl = degrees < 0.0f ? degrees + 360.0f : degrees;
}
extern "C" void func_80014100(uint8_t* rdram, recomp_context* ctx) {
    record("track sector", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7)});
    ctx->r2 = static_cast<gpr>(reply(20));
}
// Ground height near the car, sometimes above the camera.
extern "C" void func_80014390(uint8_t* rdram, recomp_context*) {
    record("ground", rdram, {});
    const uint32_t car = vehicle(static_cast<uint32_t>(get_half(rdram, 0x800ce6a8)));
    floating(rdram, 0x80098890, get_float(rdram, car + 0x18) + (steady ? -2000.0f : static_cast<float>(reply(900)) - 300.0f));
    word(rdram, 0x800ce684, 0x80261000u + reply(20) * 0x10);
    // The walk leaves its own offsets in local_x and local_z.
    floating(rdram, 0x8009884c, 321.0f);
    floating(rdram, 0x800988d8, -654.0f);
}
extern "C" void func_80037780(uint8_t* rdram, recomp_context* ctx) {
    record("rotate", rdram, {low(ctx->r4)});
    const uint32_t v = vehicle(low(ctx->r4));
    const float s = get_float(rdram, v + 0x40), c = get_float(rdram, v + 0x44);
    const float x = get_float(rdram, 0x8009884c), z = get_float(rdram, 0x800988d8);
    floating(rdram, 0x8009884c, x * c + z * s);
    floating(rdram, 0x80098890, get_float(rdram, 0x80098890) + 1.5f);
    floating(rdram, 0x800988d8, z * c - x * s);
}
extern "C" void func_8005A7B0(uint8_t* rdram, recomp_context* ctx) {
    record("wall test", rdram, {low(ctx->r4)});
    ctx->r2 = !steady && reply(3) == 0;
    if (ctx->r2 == 0) return;
    const float bearing = static_cast<float>(reply(628)) * 0.01f;
    floating(rdram, 0x800988e4, get_float(rdram, 0x8009884c) + static_cast<float>(reply(80)) - 40.0f);
    floating(rdram, 0x80098cd0, get_float(rdram, 0x800988d8) + static_cast<float>(reply(70)) - 35.0f);
    floating(rdram, 0x800a2bbc, std::sin(bearing));
    floating(rdram, 0x800a2bc4, std::cos(bearing));
}
extern "C" void func_80076338(uint8_t* rdram, recomp_context* ctx) {
    std::vector<uint32_t> arguments{low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7)};
    for (int offset = 0x10; offset < 0x28; offset += 4) arguments.push_back(stacked(rdram, ctx, offset));
    record("look at", rdram, arguments);
}

static void camera(uint8_t* rdram, unsigned page, unsigned channel, float value) {
    floating(rdram, 0x80900000u + page * 0x100 + channel * 4, value);
}

static std::vector<uint32_t> configure(uint8_t* rdram, Random& random, unsigned index) {
    enum { Intro, Pit, Chase, Cockpit, Demo };
    const unsigned scene = index % 5, channel = 1 + random.below(4), car = random.below(64);
    const uint32_t v = vehicle(car), r = racer(channel);
    pattern_tables(rdram);
    const int viewport = random.chance(80) ? static_cast<int>(channel) : random.between(1, 4);
    half(rdram, 0x800ce6a4, random.between(1, 4));
    half(rdram, 0x800ce6a6, scene == Pit ? random.between(0, 2) : viewport);
    half(rdram, 0x800ce6a8, static_cast<int>(car));
    half(rdram, 0x800ce6aa, static_cast<int>(channel));
    half(rdram, 0x800ce6b0, scene == Intro ? 0 : random.between(1, 5));
    half(rdram, 0x800ce6b2, 44);
    half(rdram, 0x800ce6b4, scene == Demo ? 4 : random.between(0, 3));
    half(rdram, 0x800ce778, random.pick({0, 5, 18, 19}));
    half(rdram, 0x800ce780, random.pick({0, 15, 16, 40}));
    half(rdram, 0x800ce782, random.pick({0, 0, 1, 30}));
    half(rdram, 0x800ce794, random.between(0, 5));
    half(rdram, 0x800ce7a8, random.chance(50));
    half(rdram, 0x800ce7bc, random.chance(50));
    half(rdram, 0x800ce808, random.pick({0, 0, 1, 2, 2}));
    half(rdram, 0x800a2dbe, random.between(0, 3));
    word(rdram, 0x800a2bfc, 0x80200000u + random.below(2) * 0x7a50);
    word(rdram, 0x800bf1c4, 0x80261000u);
    for (uint32_t i = 0; i < 24; ++i) half(rdram, 0x8026100cu + i * 0x10, static_cast<int>(100 + i));
    for (uint32_t port = 1; port < 5; ++port) half(rdram, 0x800a39da + port * 6, random.pick({0, 0, 2, 8, 0x4000}));

    half(rdram, racer(static_cast<uint32_t>(viewport)) + 2, random.chance(25));
    half(rdram, r + 0x02, random.chance(25));
    half(rdram, r + 0x24, random.between(0, 19));
    half(rdram, r + 0x26, random.between(0, 19));
    half(rdram, r + 0x50, scene == Pit);
    const float x = random.range(-40000.0f, 40000.0f), y = random.range(1500.0f, 5000.0f);
    const float z = random.range(-40000.0f, 40000.0f);
    floating(rdram, v + 0x14, x);
    floating(rdram, v + 0x18, y);
    floating(rdram, v + 0x1c, z);
    const float lean_x = random.range(-0.4f, 0.4f), lean_z = random.range(-0.4f, 0.4f);
    floating(rdram, v + 0x20, lean_x);
    floating(rdram, v + 0x24, std::sqrt(1.0f - lean_x * lean_x - lean_z * lean_z));
    floating(rdram, v + 0x28, lean_z);
    const float heading = random.range(-3.2f, 3.2f), speed = random.range(0.0f, 300.0f);
    floating(rdram, v + 0x40, std::sin(heading));
    floating(rdram, v + 0x44, std::cos(heading));
    floating(rdram, v + 0x6c, std::sin(heading) * speed);
    floating(rdram, v + 0x74, std::cos(heading) * speed);
    for (uint32_t i = 0; i < 6 * 0x30; i += 4)
        floating(rdram, 0x801e9eccu + i, i % 16 == 12 ? random.range(-3.2f, 3.2f) : random.range(-40000.0f, 40000.0f));

    const int view = random.between(0, 2);
    half(rdram, 0x80900000u + channel * 2, view);
    static const int distances[] = {50, 99, 100};
    static const int far[] = {101, 160, 260, 600, 680, 720, 760, 900, 1500, 40000};
    int wanted = get_half(rdram, 0x8013e610u + static_cast<uint32_t>(view * 12 + random.between(1, 5) * 2));
    if (random.chance(50)) wanted += random.pick({-80, -79, 0, 79, 80});
    half(rdram, 0x80900100u + channel * 2,
         scene == Cockpit ? random.pick(distances) : random.chance(50) && wanted > 100 ? wanted : random.pick(far));
    half(rdram, 0x80900200u + channel * 2, random.chance(50) ? 0 : random.between(-180, 360));
    const float course = heading + (random.chance(30) ? 0.0f : random.range(-0.8f, 0.8f));
    camera(rdram, 4, channel, std::sin(course));
    camera(rdram, 5, channel, std::cos(course));
    const float lag = random.chance(40) ? 0.0f : random.range(-0.0697f, 0.0697f);
    floating(rdram, 0x800a2f40u + channel * 4, lag);
    floating(rdram, 0x800a2f68u + channel * 4, std::cos(lag));
    const float reach = random.chance(50) ? 700.0f : random.range(100.0f, 3000.0f);
    camera(rdram, 6, channel, x - std::sin(course) * reach);
    camera(rdram, 7, channel, y + random.range(-100.0f, 900.0f));
    camera(rdram, 8, channel, z - std::cos(course) * reach);
    camera(rdram, 9, channel, random.range(-400.0f, 400.0f));
    camera(rdram, 10, channel, random.range(15.0f, 50.0f));
    camera(rdram, 11, channel, random.range(-400.0f, 400.0f));
    if (scene == Intro) {
        // Far from the car, near it, or arrived and circling it.
        const float offset = random.pick({0, 0, 0, 60, 99, 101, 4000}) * 1.0f, way = random.range(-3.2f, 3.2f);
        const float tx = x + std::sin(way) * offset, tz = z + std::cos(way) * offset;
        camera(rdram, 9, channel, tx);
        camera(rdram, 10, channel, offset == 0.0f ? y + 100.0f : y + random.range(0.0f, 200.0f));
        camera(rdram, 11, channel, tz);
        // Level with the car on one or two axes only.
        if (random.chance(8)) {
            const bool level = random.chance(50);
            camera(rdram, 9, channel, x);
            camera(rdram, 10, channel, level ? y + 100.0f : y + 900.0f);
            camera(rdram, 11, channel, level ? z + 900.0f : z);
        }
        const float orbit = random.pick({40, 90, 300, 850, 895, 1100, 1210, 1300, 6000}) * 1.0f;
        const float at = random.range(-3.2f, 3.2f);
        camera(rdram, 6, channel, tx + std::sin(at) * orbit);
        camera(rdram, 7, channel, y + random.pick({50, 180, 204, 500}) * 1.0f);
        camera(rdram, 8, channel, tz + std::cos(at) * orbit);
        const float before = random.range(-3.2f, 3.2f);
        camera(rdram, 4, channel, std::sin(before));
        camera(rdram, 5, channel, std::cos(before));
    }
    return {};
}

struct Eye { float x, y, z, forward_x, forward_z, target_x, target_y, target_z; };

// One update of the compiled guest from the same start, with the player's movement.
static Eye moved(const std::vector<uint8_t>& start, float yaw, float pitch, float zoom) {
    auto memory = start;
    orbit[0] = yaw;
    orbit[1] = pitch;
    orbit[2] = zoom;
    steady = true;
    run(func_80032450, memory, {}, kNoResult);
    steady = false;
    orbit[0] = orbit[1] = orbit[2] = 0.0f;
    uint8_t* rdram = memory.data();
    const uint32_t channel = static_cast<uint32_t>(get_half(rdram, 0x800ce6aa));
    const uint32_t v = vehicle(static_cast<uint32_t>(get_half(rdram, 0x800ce6a8)));
    const auto table = [&](unsigned page) { return get_float(rdram, 0x80900000u + page * 0x100 + channel * 4); };
    return {table(6) - get_float(rdram, v + 0x14), table(7) - get_float(rdram, v + 0x18),
            table(8) - get_float(rdram, v + 0x1c), table(13), table(12), table(9), table(10), table(11)};
}

// The movement that follows the car, one enum camera_orbit part at a time.
static Eye with_part(const std::vector<uint8_t>& start, int part, float value) {
    orbit[part] = value;
    const Eye eye = moved(start, 0, 0, 0);
    orbit[part] = 0.0f;
    return eye;
}

static int check_orbit(const std::vector<uint8_t>& base) {
    const auto near = [](float a, float b, float within) { return std::abs(a - b) <= within; };
    const auto turned = [](const Eye& from, const Eye& to) { // signed degrees between the two view directions
        return std::atan2(from.forward_x * to.forward_z - from.forward_z * to.forward_x,
                          from.forward_x * to.forward_x + from.forward_z * to.forward_z) * 57.29578f;
    };
    for (unsigned index = 0; index < 400; ++index) {
        const bool chase = index % 2 == 0;
        auto memory = base;
        Random random{index * 977u + 5u};
        configure(memory.data(), random, chase ? 2 : 3);
        uint8_t* rdram = memory.data();
        const uint32_t channel = static_cast<uint32_t>(get_half(rdram, 0x800ce6aa));
        half(rdram, 0x800ce6a6, static_cast<int>(channel));
        half(rdram, 0x800ce6b4, 0);
        half(rdram, 0x800ce808, 0);
        half(rdram, 0x800a39da + channel * 6, 0);
        half(rdram, racer(channel) + 2, 0);
        half(rdram, 0x80900200u + channel * 2, 0);
        half(rdram, 0x80900000u + channel * 2, chase ? 1 : 0);
        half(rdram, 0x80900100u + channel * 2, chase ? 900 : 100);
        const Eye still = moved(memory, 0, 0, 0), side = moved(memory, 90, 0, 0), other = moved(memory, -30, 0, 0);
        bool good = near(turned(still, side), 90.0f, 1.0f) && near(turned(still, other), -30.0f, 1.0f);
        if (chase) {
            const float reach = std::hypot(still.x, still.z);
            const Eye raised = moved(memory, 0, 50, 0), wide = moved(memory, 0, 0, 0.6f);
            good = good && near(std::hypot(side.x, side.z), reach, 0.1f) && near(turned(still, raised), 0.0f, 0.1f) &&
                   std::hypot(raised.x, raised.z) < reach && raised.y > still.y + 300.0f &&
                   near(std::hypot(wide.x, wide.z), reach * 1.6f, 0.1f);
            // To the right of the view and up, by as many units as asked for.
            const Eye sway = with_part(memory, CAMERA_SWAY, 40.0f), shake = with_part(memory, CAMERA_SHAKE_X, 40.0f),
                      jolt = with_part(memory, CAMERA_SHAKE_Y, 12.0f), lean = with_part(memory, CAMERA_LEAN, 2.0f);
            const float along = (sway.x - still.x) * still.forward_z - (sway.z - still.z) * still.forward_x;
            good = good && near(along, 40.0f, 0.5f) && shake.x == sway.x && shake.z == sway.z &&
                   near(jolt.y, still.y + 12.0f, 0.1f) && jolt.x == still.x && lean.x == still.x &&
                   lean.y == still.y && lean.forward_x == still.forward_x;
        } else {
            const Eye up = moved(memory, 0, -20, 0), down = moved(memory, 0, 20, 0);
            good = good && side.x == still.x && side.y == still.y && side.z == still.z &&
                   near(turned(still, up), 0.0f, 0.1f) && up.target_y > still.target_y + 3.0f &&
                   down.target_y < still.target_y - 3.0f;
            // The hood is higher than the driver, and the bumper lower and further ahead.
            const Eye hood = with_part(memory, CAMERA_MOUNT, CAMERA_MOUNT_HOOD),
                      bumper = with_part(memory, CAMERA_MOUNT, CAMERA_MOUNT_BUMPER);
            good = good && near(hood.y, still.y + 54.0f, 0.1f) && near(bumper.y, still.y - 35.0f, 0.1f) &&
                   near(turned(still, hood), 0.0f, 1.0f) && near(turned(still, bumper), 0.0f, 2.0f) &&
                   std::hypot(bumper.x, bumper.z) > std::hypot(still.x, still.z) + 100.0f;
        }
        // The title screen's demo keeps the driver's place, whatever the last race used.
        if (!chase) {
            auto demo = memory;
            half(demo.data(), 0x800ce6b4, 4);
            const Eye plain = moved(demo, 0, 0, 0), mounted = with_part(demo, CAMERA_MOUNT, CAMERA_MOUNT_HOOD);
            good = good && plain.x == mounted.x && plain.y == mounted.y && plain.z == mounted.z;
        }
        // Looking back and pause menu 2 own the camera.
        for (const bool pause : {false, true}) {
            auto held = memory;
            if (pause) half(held.data(), 0x800ce808, 2);
            else half(held.data(), 0x800a39da + channel * 6, 2);
            const Eye plain = moved(held, 0, 0, 0);
            for (int part = CAMERA_SWAY; part <= CAMERA_SHAKE_Y; ++part) orbit[part] = 9.0f;
            if (!pause) orbit[CAMERA_MOUNT] = CAMERA_MOUNT_HOOD;
            const Eye stick = moved(held, 70, 40, 0.6f);
            for (int part = CAMERA_SWAY; part < CAMERA_PART_COUNT; ++part) orbit[part] = 0.0f;
            good = good && plain.x == stick.x && plain.y == stick.y && plain.z == stick.z &&
                   plain.target_x == stick.target_x && plain.target_z == stick.target_z;
        }
        if (!good) {
            std::cerr << "player camera movement is wrong in case " << index << ": eye " << still.x << ' ' << still.y << ' '
                      << still.z << ", turned " << turned(still, side) << " and " << turned(still, other) << '\n';
            if (!chase) {
                const Eye up = moved(memory, 0, -20, 0);
                std::cerr << "looking up turned " << turned(still, up) << ", target y " << still.target_y << " to " << up.target_y << '\n';
            }
            return 1;
        }
    }
    return 0;
}

// The guest applies the host's view to its table and its distance, but only
// while the player races and no pause menu is open.
static int check_view(const std::vector<uint8_t>& base) {
    for (const int guard : {0, 1, 2}) {
        auto memory = base;
        Random random{4242u};
        configure(memory.data(), random, 2);
        uint8_t* rdram = memory.data();
        const uint32_t channel = static_cast<uint32_t>(get_half(rdram, 0x800ce6aa));
        half(rdram, 0x800ce6b4, 0);
        half(rdram, 0x800ce6a4, 1);
        half(rdram, 0x800ce808, guard == 1 ? 1 : 0);
        half(rdram, racer(channel) + 2, guard == 2 ? 1 : 0);
        half(rdram, 0x80900000u + channel * 2, 1);
        half(rdram, 0x80900100u + channel * 2, 900);
        asked_view = 2;
        steady = true;
        run(func_80032450, memory, {}, kNoResult);
        steady = false;
        asked_view = -1;
        const int shown = get_half(memory.data(), 0x80900000u + channel * 2);
        const int distance = get_half(memory.data(), 0x80900100u + channel * 2);
        if (shown != (guard ? 1 : 2) || distance != (guard ? 900 : 980)) {
            std::cerr << "the host's view was applied wrongly in case " << guard << ": view " << shown << ", distance "
                      << distance << '\n';
            return 1;
        }
    }
    return 0;
}

// The host's camera can stand exactly above the car that it looks at. retail_course.h
// answers every question with 0, which puts both at the same place.
static int check_watched_from_above(const std::vector<uint8_t>& base) {
    constexpr int kWatch = 4;
    for (unsigned index = 0; index < 50; ++index) {
        auto memory = base;
        Random random{911u + index * 37u};
        configure(memory.data(), random, 2);
        half(memory.data(), 0x800ce808, kWatch);
        run(func_80032450, memory, {}, kNoResult);
        uint8_t* rdram = memory.data();
        const uint32_t channel = static_cast<uint32_t>(get_half(rdram, 0x800ce6aa));
        for (unsigned page = 6; page <= 11; ++page)
            if (!std::isfinite(get_float(rdram, 0x80900000u + page * 0x100 + channel * 4))) {
                std::cerr << "the watched car has no camera from above, table " << page << '\n';
                return 1;
            }
    }
    return 0;
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    if (check_orbit(base) || check_view(base) || check_watched_from_above(base)) return 1;
    return compare("race camera", func_80032450, func_80032450_reference, base, 12000, configure,
                   {// A halfword distance is never negative as a word.
                    0x800326d8u, 0x800327b0u, 0x80033d30u, 0x80033dacu, 0x80033e2cu, 0x80033ea8u,
                    // Its unsigned conversion never overflows.
                    0x800341f4u, 0x80034228u, 0x80034229u, 0x80034251u,
                    0x80034734u, 0x80034768u, 0x80034769u, 0x80034791u,
                    // The intro camera already took race phase 0.
                    0x8003336du});
}
