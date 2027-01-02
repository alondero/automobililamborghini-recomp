// USA minimap parity against its generated ROM oracle.
#include "emitter_stubs.h"
#include "retail_course.h"
using namespace parity;

PARITY_BODY(func_80054FFC);

constexpr uint32_t kPercent = 0x80500000u, kWaypoints = 0x80510000u;   // outside the game's data

extern "C" {
double lambo_wdc_map_factor(uint8_t* rdram) { return get_word(rdram, kPercent) / 100.0; }
void lambo_get_map_percent(uint8_t* rdram, recomp_context* ctx) { ctx->r2 = get_word(rdram, kPercent); }
void func_80037F5C(uint8_t* rdram, recomp_context* ctx) {
    record("angle", rdram, {bits(ctx->f12.fl), bits(ctx->f14.fl)});
    ctx->f0.fl = static_cast<float>(reply(36000)) / 100.0f;
}
void func_80076024(uint8_t* rdram, recomp_context* ctx) {
    record("rotate", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7), stacked(rdram, ctx, 0x10)});
    fill_matrix(rdram, low(ctx->r4));
}
void func_800751E4(uint8_t* rdram, recomp_context* ctx) {
    record("scale", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7)});
    fill_matrix(rdram, low(ctx->r4));
}
}

static std::vector<uint32_t> frame(uint8_t* rdram, Random& random, unsigned) {
    pattern_tables(rdram);
    const int field = random.chance(20) ? random.between(0, 16) : random.between(1, 6);
    half(rdram, 0x800ce7ac, field);
    half(rdram, 0x800ce794, random.between(0, 5));
    half(rdram, 0x8008c184, random.between(0, 1));
    half(rdram, 0x800986b8, random.between(0, 40));
    word(rdram, 0x800a39cc, 0x80400000u);
    word(rdram, 0x800bf1c8, kWaypoints);
    word(rdram, kPercent, static_cast<uint32_t>(random.pick({100, 100, 85, 37, 160})));
    for (int channel = 1; channel <= 16; ++channel) {
        half(rdram, kBodyMap + channel * 2, 17 - channel);
        half(rdram, vehicle(17 - channel) + 0x0e, channel);
        half(rdram, racer(channel) + 4, random.between(1, 4));
        const uint32_t point = random.below(200);
        half(rdram, racer(channel) + 0x0e, static_cast<int>(point));
        floating(rdram, kWaypoints + point * 16, random.range(-1500.0f, 1500.0f));
        floating(rdram, kWaypoints + point * 16 + 4, random.range(-1500.0f, 1500.0f));
    }
    const float turn = random.range(-3.1f, 3.1f);
    float_arguments = {random.range(20.0f, 300.0f), random.range(20.0f, 220.0f)};
    const uint32_t shadow = (random.next() << 16) | (random.chance(50) ? random.below(3) : 0);
    return {bits(0.0f), bits(0.0f), bits(std::sin(turn)), bits(std::cos(turn)), bits(random.range(0.3f, 1.2f)), shadow};
}

// In a mirrored race the outline turns the other way and every square is as far from the
// middle on the other side.
static int check_mirrored(const std::vector<uint8_t>& base) {
    struct Drawn { std::vector<Call> calls; std::vector<int> squares; };
    unsigned squares = 0;
    for (unsigned i = 0; i < 300; ++i) {
        float middle = 0;
        const auto draw = [&](bool mirrored) {
            std::vector<uint8_t> memory = base;
            Random random{0x55aa1u + i * 131u};
            const auto arguments = frame(memory.data(), random, i);
            middle = float_arguments[0];
            course_mirrored = mirrored;
            run(func_80054FFC, memory, arguments, kNoResult);
            course_mirrored = 0;
            Drawn result{calls, {}};
            const uint32_t end = static_cast<uint32_t>(get_word(memory.data(), 0x800a39cc));
            for (uint32_t a = 0x80400000u; a < end; a += 8) {
                const uint32_t command = static_cast<uint32_t>(get_word(memory.data(), a));
                const uint32_t corner = static_cast<uint32_t>(get_word(memory.data(), a + 4));
                // A racer's square is the rectangle of texture tile 0; the other one is its number.
                if (command >> 24 == 0xe4 && (corner >> 24) == 0) result.squares.push_back(int(corner >> 14 & 0x3ff));
            }
            return result;
        };
        const Drawn plain = draw(false), mirror = draw(true);
        if (plain.squares.size() != mirror.squares.size() || plain.calls.size() != mirror.calls.size()) return 1;
        for (size_t k = 0; k < plain.calls.size(); ++k) {
            const auto& a = plain.calls[k];
            const auto& b = mirror.calls[k];
            const size_t turned = a.service == "rotate" || a.service == "scale" ? 1 : 99;
            for (size_t n = 0; n < a.arguments.size(); ++n)
                if (b.arguments[n] != (n == turned && (a.arguments[n] & 0x7fffffffu) ? a.arguments[n] ^ 0x80000000u : a.arguments[n])) {
                    std::cerr << "mirrored map, " << a.service << " argument " << n << '\n';
                    return 1;
                }
        }
        for (size_t k = 0; k < plain.squares.size(); ++k) {
            const int left = plain.squares[k], right = mirror.squares[k];
            if (left < 2 || right < 2 || left > 500 || right > 500) continue; // off the picture: the corner wraps
            ++squares;
            if (std::abs(static_cast<float>(left + right) - 2 * middle) > 2) {
                std::cerr << "mirrored square at " << right << " for " << left << " around " << middle << '\n';
                return 1;
            }
        }
    }
    if (squares < 300) { std::cerr << "only " << squares << " squares\n"; return 1; }
    std::cout << "mirrored map passed: " << squares << " squares\n";
    return 0;
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    return COMPARE_BODY(func_80054FFC, base, 4000, frame, {}) | check_mirrored(base);
}
