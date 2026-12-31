// Menu item renderer parity against the recompiled USA ROM, then the layout of
// the port's option screens, which reuse the same item records and ROM words.
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <set>
#include <string>
#include <vector>
#include "recomp.h"
#include "guest_patch_data.inc"
#include "option_ids.h"

extern "C" void lambo_quick_restart(uint8_t*, recomp_context* ctx) { ctx->r2 = 0; }     // as the original

extern "C" void menu_items_reference(uint8_t*, recomp_context*);
extern "C" void func_80042270(uint8_t*, recomp_context*);
extern "C" void native_options_frame(uint8_t*, recomp_context*);
extern "C" void native_options_adjust(uint8_t*, recomp_context*);

namespace {
constexpr uint32_t kState = 0x80098560, kItems = 0x80098588, kItem = 0x8009858c, kNext = 0x8009858e;
constexpr uint32_t kWords = 0x801e9fb0, kScreens = 0x801eb320, kGfx = 0x800a39cc;
// The menu asset block: ROM 0x149610 is copied to 0x801E9EB0.
constexpr uint32_t kAssetRom = 0x149610, kAsset = 0x801e9eb0, kAssetSize = 0x10000;
struct Call {
    uint32_t id;
    std::array<uint32_t, 6> args;
    uint32_t item, next, scratch, gfx;
    std::string text;
    bool operator==(const Call&) const = default;
};
std::vector<Call> calls;
unsigned input_mode;
std::array<int, OPTION_COUNT> option_values{};
std::set<uint32_t> unavailable;
std::vector<std::pair<uint32_t, int>> steps;

gpr address(uint32_t a) { return (gpr)(int32_t)a; }
int half(uint8_t* rdram, uint32_t a) { return MEM_H(0, address(a)); }
uint32_t word(uint8_t* rdram, uint32_t a) { return MEM_W(0, address(a)); }
void set_half(uint8_t* rdram, uint32_t a, int v) { MEM_H(0, address(a)) = v; }
void set_word(uint8_t* rdram, uint32_t a, uint32_t v) { MEM_W(0, address(a)) = v; }
void set_byte(uint8_t* rdram, uint32_t a, int v) { MEM_B(0, address(a)) = v; }
std::string text_at(uint8_t* rdram, uint32_t a) {
    std::string out;
    while (const int c = MEM_BU(0, address(a++))) {
        out += char(c);
        if (out.size() > 64) { std::cerr << "unterminated menu text\n"; std::abort(); }
    }
    return out;
}
std::string word_text(uint8_t* rdram, uint32_t index) { return text_at(rdram, word(rdram, kWords + index * 4)); }

void record(uint32_t id, uint8_t* rdram, recomp_context* ctx, unsigned args) {
    Call call{id, {}, uint32_t(half(rdram, kItem)), uint32_t(half(rdram, kNext)),
              uint32_t(half(rdram, 0x80098830)), word(rdram, kGfx), {}};
    const uint32_t values[] = {(uint32_t)ctx->r4, (uint32_t)ctx->r5, (uint32_t)ctx->r6, (uint32_t)ctx->r7,
                               (uint32_t)MEM_W(16, ctx->r29), (uint32_t)MEM_W(20, ctx->r29)};
    for (unsigned i = 0; i < args; ++i) call.args[i] = values[i];
    if (id == 2 || (id == 3 && int(call.args[5]) == 0)) call.text = word_text(rdram, call.args[0]);
    calls.push_back(call);
}
void require(bool condition, const std::string& message) {
    if (condition) return;
    std::cerr << "FAIL: " << message << '\n';
    std::exit(1);
}
}

// The input handler runs inside the walk and may move the selection, change
// the screen, or leave a stale item table behind.
extern "C" void func_800427D4(uint8_t* rdram, recomp_context* ctx) {
    record(1, rdram, ctx, 0);
    if (input_mode == 1) set_half(rdram, kNext, half(rdram, kNext) + 1);
    if (input_mode == 2) set_half(rdram, kState, half(rdram, kState) % 31 + 1);
    if (input_mode == 3) set_half(rdram, kNext, 100);
}
extern "C" void func_8004A25C(uint8_t* r, recomp_context* c) { record(2, r, c, 5); }
extern "C" void func_8004AC90(uint8_t* r, recomp_context* c) { record(3, r, c, 6); }
extern "C" void func_8004AFD8(uint8_t* r, recomp_context* c) { record(4, r, c, 4); }
extern "C" void func_8004DB08(uint8_t* r, recomp_context* c) { record(5, r, c, 3); }
extern "C" void func_8004A9B8(uint8_t* r, recomp_context* c) { record(6, r, c, 0); }
extern "C" void func_800454DC(uint8_t* r, recomp_context* c) { record(7, r, c, 6); }
extern "C" void func_800486D8(uint8_t* rdram, recomp_context* c) {
    record(8, rdram, c, 0);
    const int screen = half(rdram, kState);
    calls.back().text = word_text(rdram, screen <= 36 ? 72 + screen : 72);
}
extern "C" void func_80049024(uint8_t* r, recomp_context* c) { record(9, r, c, 4); }
extern "C" void func_800383A8(uint8_t*, recomp_context*) {}
// toggle_setting_button, the GAME screen DIFFICULTY callback.
extern "C" void func_8003E698(uint8_t* rdram, recomp_context*) {
    const uint32_t list = word(rdram, kItems);
    const uint32_t item = uint32_t(half(rdram, kItem));
    const uint32_t value = word(rdram, list + item * 32 + 8);
    require(value != 0, "toggle without a value pointer");
    set_half(rdram, value, half(rdram, value) ^ 1);
}
extern "C" void lambo_option_value(uint8_t*, recomp_context* c) { c->r2 = option_values.at(c->r4); }
extern "C" void lambo_option_available(uint8_t*, recomp_context* c) { c->r2 = !unavailable.contains(c->r4); }
extern "C" void lambo_option_step(uint8_t*, recomp_context* c) { steps.push_back({c->r4, int(c->r5)}); }
extern "C" recomp_func_t* get_function(int32_t) { std::abort(); }
extern "C" void switch_error(const char*, uint32_t, uint32_t) { std::abort(); }

namespace {
template <typename Function>
recomp_context call(Function function, std::vector<uint8_t>& ram, gpr a0 = 0) {
    recomp_context ctx{};
    ctx.r29 = address(0x807ff000);
    ctx.f_odd = &ctx.f0.u32h;
    ctx.r4 = a0;
    calls.clear();
    function(ram.data(), &ctx);
    require(ctx.r29 == address(0x807ff000), "stack pointer");
    return ctx;
}

unsigned rom_parity(const std::vector<uint8_t>& initial) {
    unsigned count = 0;
    // Every range a case writes. Resetting only these keeps the full-RAM
    // comparison below affordable.
    constexpr std::array<std::pair<size_t, size_t>, 4> kDirty{{
        {0x98000, 0xd1000}, {0x1e9000, 0x1fa000}, {0x300000, 0x300100}, {0x700000, 0x701000}}};
    const auto reset = [&](std::vector<uint8_t>& ram, const std::vector<uint8_t>& from) {
        for (const auto& [begin, end] : kDirty) std::copy(from.begin() + begin, from.begin() + end, ram.begin() + begin);
    };
    auto expected = initial, actual = initial;
    for (int screen = 1; screen <= 31; ++screen) {
        if (screen == 4) continue; // The port owns the OPTIONS list.
#ifndef LAMBO_GUEST_VANILLA
        if (screen == 11) continue; // The port owns the Arcade series list.
#endif
        for (unsigned n = 0; n < 128; ++n) {
            reset(expected, initial);
            auto* rdram = expected.data();
            const uint32_t items = word(rdram, kScreens + screen * 4);
            unsigned length = 0;
            while (half(rdram, items + length * 32) >= 0) ++length;
            set_half(rdram, kState, screen);
            set_half(rdram, kState + 2, screen);
            set_half(rdram, kNext, n % 16 == 15 ? 100 : n % length);
            set_half(rdram, 0x80098590, int(n * 37 % 256) - (n % 9 == 0 ? 256 : 0));
            const int left = 20 + int(n % 40), top = 16 + int(n % 80);
            set_half(rdram, 0x8009859c, left);
            set_half(rdram, 0x8009859e, top);
            set_half(rdram, 0x800985a0, left + 150 + int(n % 67));
            set_half(rdram, 0x800985a2, top + 120);
            set_word(rdram, kGfx, 0x80700000 + n * 8);
            for (unsigned i = 0; i < length; ++i) {
                const uint32_t item = items + i * 32;
                if ((n >> 3) % 3 == i % 3) set_half(rdram, item + 2, -1);
                if (const uint32_t value = word(rdram, item + 8))
                    set_half(rdram, value, half(rdram, item + 0x18) ? int(n * 91) - 4000 : int((n + i) % 3));
                if (n % 11 == 0) set_half(rdram, item, i % 9); // kinds 7 and 8 draw nothing
            }
            // An emptied list and the unmapped kinds are ROM-reachable branches.
            if (n == 77) set_half(rdram, items, -1);
            if (n % 11 == 0)
                for (unsigned i = 0; i < length; ++i)
                    if (half(rdram, items + i * 32) == 0 && half(rdram, items + i * 32 + 0x18) != 0 &&
                        !word(rdram, items + i * 32 + 8)) set_word(rdram, items + i * 32 + 8, 0x80300000);
            input_mode = n / 32;
            reset(actual, expected);
            call(menu_items_reference, expected);
            const auto reference = calls;
            call(func_80042270, actual);
            require(calls == reference, "calls, screen " + std::to_string(screen) + " case " + std::to_string(n) +
                " " + std::to_string(calls.size()) + "/" + std::to_string(reference.size()));
            // Excluded: compiler-owned stack and the patch image itself.
            for (const auto& [begin, end] : {std::pair<size_t, size_t>{0, 0x7fe000}, {0x7ff000, 0x801000}, {0x900000, 0x924000}})
                require(std::memcmp(expected.data() + begin, actual.data() + begin, end - begin) == 0,
                        "RAM, screen " + std::to_string(screen) + " case " + std::to_string(n));
            ++count;
        }
    }
    return count;
}

#ifndef LAMBO_GUEST_VANILLA
struct Item {
    int kind, availability; uint32_t activate, value; int x, y;
    std::array<int, 4> neighbor; int label; std::array<int, 3> choice;
};
std::vector<Item> items(uint8_t* rdram) {
    std::vector<Item> out;
    for (uint32_t a = word(rdram, kItems); half(rdram, a) >= 0; a += 32) {
        Item item{half(rdram, a), half(rdram, a + 2), word(rdram, a + 4), word(rdram, a + 8),
                  half(rdram, a + 12), half(rdram, a + 14), {}, half(rdram, a + 0x18), {}};
        for (int i = 0; i < 4; ++i) item.neighbor[i] = half(rdram, a + 16 + i * 2);
        for (int i = 0; i < 3; ++i) item.choice[i] = half(rdram, a + 0x1a + i * 2);
        out.push_back(item);
        require(out.size() < 32, "port item list has no end");
    }
    return out;
}

// The ROM's selection rule: skip unavailable items in the same direction.
int move(const std::vector<Item>& list, int from, int direction) {
    int next = list[from].neighbor[direction];
    if (next == -1) return -1;
    for (unsigned guard = 0; list.at(next).availability < 0; ++guard) {
        next = list[next].neighbor[direction];
        require(guard < list.size() && next >= 0, "selection cannot leave a greyed row");
    }
    return next;
}

int text_width(uint8_t* rdram, const std::string& text) {
    int width = 0;
    for (const char c : text) {
        require(c >= 32 && c < 92, "no glyph for " + text);
        width += half(rdram, 0x801e9f38 + (c - 32) * 2);
    }
    return width;
}

void port_screens(const std::vector<uint8_t>& initial) {
    input_mode = 0;
    // Widest value of every choice list, plus each named entry.
    constexpr std::array<int, OPTION_COUNT> kChoices = [] {
        std::array<int, OPTION_COUNT> counts{};
        counts.fill(2);
        counts[OPTION_WINDOW_SIZE] = WINDOW_SIZE_CUSTOM + 1;
        counts[OPTION_HUD_POSITION] = counts[OPTION_RESOLUTION] = counts[OPTION_FRAME_RATE] = 3;
        counts[OPTION_SUPERSAMPLING] = counts[OPTION_ANTIALIASING] = 4;
        counts[OPTION_TRACK_DETAIL] = TRACK_DETAIL_CUSTOM + 1;
        counts[OPTION_DRAW_DISTANCE] = DRAW_DISTANCE_CUSTOM + 1;
        counts[OPTION_ARCADE_TIME_BONUS] = ARCADE_TIME_BONUS_CHOICES;
        counts[OPTION_WEATHER] = WEATHER_CHOICES;
        return counts;
    }();
    const std::set<uint32_t> numbers{OPTION_FRAME_LIMIT, OPTION_FOG, OPTION_CAMERA_DISTANCE, OPTION_CAMERA_HEIGHT,
        OPTION_FIELD_OF_VIEW, OPTION_RACE_CARS, OPTION_MENU_STICK};
    std::set<uint32_t> shown;
    std::set<std::string> texts;
    for (int screen : {4, 32, 33, 34, 35, 36}) {
        for (int pass = 0; pass < 16; ++pass) {
            for (uint32_t id = 0; id < OPTION_COUNT; ++id)
                option_values[id] = numbers.contains(id) ? (pass % 3 == 0 ? (id == OPTION_FIELD_OF_VIEW ? 60 : 300) : pass % 3 == 1 ? 0 : id == OPTION_FIELD_OF_VIEW ? -20 : 100)
                                                         : pass % kChoices[id];
            unavailable.clear();
            for (uint32_t id = 0; id < OPTION_COUNT; ++id) if (pass >= 12 && id % (pass - 10) == 0) unavailable.insert(id);
            auto ram = initial;
            auto* rdram = ram.data();
            set_half(rdram, kState, screen);
            set_half(rdram, kState + 2, screen);
            set_half(rdram, 0x80098590, 255);
            set_word(rdram, kGfx, 0x80700000);
            const auto words = std::vector<uint8_t>(ram.begin() + (kWords & 0xffffff), ram.begin() + (kWords & 0xffffff) + 109 * 4);
            if (screen == 4) call(func_80042270, ram);
            else require(uint32_t(call(native_options_frame, ram).r2) == 1, "port screen was not drawn");
            const auto drawn = calls;
            require(std::equal(words.begin(), words.end(), ram.begin() + (kWords & 0xffffff)), "ROM words were not restored");
            const auto list = items(rdram);
            require(list[0].kind == 1 && list[0].activate == 0x8003eacc && list[0].label == 29, "DONE opens selected");
            require(half(rdram, 0x800985a2) == 226 && half(rdram, 0x8009859e) >= 16, "panel leaves the screen");

            std::set<int> reached{0};
            for (std::vector<int> open{0}; !open.empty();) {
                const int from = open.back();
                open.pop_back();
                for (int direction = 0; direction < 4; ++direction) {
                    const int next = move(list, from, direction);
                    if (next < 0) continue;
                    require(list[next].kind != 0, "a value plate can be selected");
                    if (reached.insert(next).second) open.push_back(next);
                }
            }
            for (size_t i = 0; i < list.size(); ++i)
                require(reached.contains(int(i)) == (list[i].kind != 0 && list[i].availability >= 0),
                        "screen " + std::to_string(screen) + " item " + std::to_string(i) + " selection");
            // Down from DONE visits every row once and returns; Up retraces it.
            std::vector<int> down{0}, up{0};
            do down.push_back(move(list, down.back(), 1)); while (down.back() != 0 && down.size() < 20);
            do up.push_back(move(list, up.back(), 0)); while (up.back() != 0 && up.size() < 20);
            require(down.back() == 0 && up.back() == 0 && down.size() == up.size(), "vertical selection loop");

            for (const auto& entry : drawn) {
                if (entry.id != 2 && entry.id != 3) continue;
                texts.insert(entry.text);
                // The ROM's own longest button word is "STEERING WHEEL".
                require(text_width(rdram, entry.text) <= text_width(rdram, "STEERING WHEEL"), "too wide: " + entry.text);
            }
            // Number text sits between two arrow plates.
            for (size_t i = 0; i + 1 < list.size(); ++i)
                if (list[i + 1].kind == 4)
                    for (const auto& entry : drawn)
                        if (entry.id == 3 && entry.item == i) {
                            require(text_width(rdram, entry.text) <= 22, "number overlaps its arrows: " + entry.text);
                            require(list[i].x - list[i + 1].x == 27 && list[i + 2].x - list[i].x == 27, "arrow spacing");
                        }

            if (screen == 4) continue;
            const auto title = std::find_if(drawn.begin(), drawn.end(), [](const Call& c) { return c.id == 8; });
            require(title != drawn.end() && title->text.find_first_not_of("[ABCDEFGHIJKLMNOPQRSTUVWXYZ") == std::string::npos,
                    "title font has letters only");
            for (size_t i = 1; i < list.size(); ++i) {
                if (list[i].kind == 0) continue;
                set_half(rdram, kItem, int(i));
                steps.clear();
                const bool used = call(native_options_adjust, ram, 3).r2 != 0;
                require(used == (list[i].kind == 1) && steps.size() == used, "side press on a choice row");
                if (used) {
                    require(steps[0].second == 1, "right means next");
                    shown.insert(steps[0].first);
                }
                steps.clear();
                require((call(native_options_adjust, ram, 1).r2 == 0) && steps.empty(), "vertical press is not a step");
            }
        }
    }
    for (uint32_t id = 0; id < OPTION_COUNT; ++id)
        if (id != OPTION_ARCADE_TIME_BONUS && id != OPTION_WEATHER) // ARCADE SETUP
            require(shown.contains(id) != numbers.contains(id), "option " + std::to_string(id) + " has no row");
    for (const char* text : {"3840X2160", "UNLIMITED", "CUSTOM", "FULLSCREEN", "-20", "+60", "CONTROLLERS", "GAMEPLAY"})
        require(texts.contains(text), std::string("missing text ") + text);

    auto ram = initial;
    set_half(ram.data(), kState, 5);
    require(call(native_options_frame, ram).r2 == 0 && calls.empty(), "a ROM screen was claimed by the port");
    set_half(ram.data(), kState, 38);
    require(call(native_options_frame, ram).r2 == 0 && calls.empty(), "an unknown screen was claimed by the port");
}

void port_arcade(const std::vector<uint8_t>& initial) {
    input_mode = 0;
    auto ram = initial;
    auto* rdram = ram.data();
    set_half(rdram, kState, 11);
    set_half(rdram, kState + 2, 11);
    set_half(rdram, 0x80098590, 255);
    set_word(rdram, kGfx, 0x80700000);
    const auto words = std::vector<uint8_t>(ram.begin() + (kWords & 0xffffff),
                                            ram.begin() + (kWords & 0xffffff) + 109 * 4);
    call(func_80042270, ram);
    const auto drawn = calls;
    require(std::equal(words.begin(), words.end(), ram.begin() + (kWords & 0xffffff)),
            "Arcade ROM words were not restored");
    const auto list = items(rdram);
    require(list.size() == 2, "Arcade screen item count");
    require(list[0].kind == 1 && list[0].label == 61 && list[0].x == -68 && list[0].y == 146,
            "BASIC SERIES item");
    require(list[1].kind == 1 && list[1].label == 62 && list[1].x == 68 && list[1].y == 146,
            "PRO SERIES item");
    require(list[0].neighbor == std::array<int, 4>{-1, -1, 1, 1}, "BASIC SERIES neighbors");
    require(list[1].neighbor == std::array<int, 4>{-1, -1, 0, 0}, "PRO SERIES neighbors");
    require(list[0].activate >= 0x80801000 && list[0].activate < 0x80900000 &&
            list[1].activate >= 0x80801000 && list[1].activate < 0x80900000 &&
            list[0].activate != list[1].activate, "series buttons are port actions");
    require(move(list, 0, 3) == 1 && move(list, 1, 2) == 0 && move(list, 0, 2) == 1 &&
            move(list, 1, 3) == 0, "series buttons switch sideways");
    for (int item = 0; item < 2; ++item)
        for (int direction : {0, 1})
            require(move(list, item, direction) == -1, "series screen has no vertical row");
    std::set<std::string> buttons;
    for (const auto& entry : drawn) {
        if (entry.id == 2) buttons.insert(entry.text);
        require(entry.id != 3, "Arcade screen has no value plate");
    }
    require(buttons.size() == 2 && buttons.contains("BASIC SERIES") && buttons.contains("PRO SERIES"),
            "Arcade screen button words");
    for (const auto& text : buttons)
        require(text_width(rdram, text) <= text_width(rdram, "STEERING WHEEL"),
                "Arcade button too wide: " + text);
    for (int item = 0; item < 2; ++item) {
        set_half(rdram, kItem, item);
        for (int direction = 0; direction < 4; ++direction) {
            steps.clear();
            require(call(native_options_adjust, ram, direction).r2 == 0 && steps.empty(),
                    "series buttons are not choice rows");
        }
    }
    set_half(rdram, kState, 11);
    require(call(native_options_frame, ram).r2 == 0, "the Arcade screen is drawn by the ROM body");
}

void port_setup(const std::vector<uint8_t>& initial) {
    input_mode = 0;
    unavailable.clear();
    const char* const value_text[] = {"ORIGINAL", "+2 SEC", "+4 SEC"};
    const char* const weather_text[] = {"ORIGINAL", "SUNSET", "NIGHT", "WET", "WET NIGHT", "CHANGING"};
    for (int series = 0; series < 2; ++series) {
        for (int difficulty = 0; difficulty < 2; ++difficulty) {
            for (int row = 0; row < ARCADE_TIME_BONUS_CHOICES * WEATHER_CHOICES; ++row) {
                const int value = row % ARCADE_TIME_BONUS_CHOICES, weather = row / ARCADE_TIME_BONUS_CHOICES;
                option_values[OPTION_ARCADE_TIME_BONUS] = value;
                option_values[OPTION_WEATHER] = weather;
                auto ram = initial;
                auto* rdram = ram.data();
                set_half(rdram, kState, 37);
                set_half(rdram, kState + 2, 37);
                set_half(rdram, 0x80098590, 255);
                set_half(rdram, 0x800ce794, series ? 3 : 0);
                set_half(rdram, 0x800ce7a4, difficulty);
                set_half(rdram, 0x800a3a58, 0);
                set_word(rdram, kGfx, 0x80700000);
                const auto words = std::vector<uint8_t>(ram.begin() + (kWords & 0xffffff),
                                                        ram.begin() + (kWords & 0xffffff) + 109 * 4);
                require(uint32_t(call(native_options_frame, ram).r2) == 1,
                        "Arcade setup screen was not drawn");
                const auto drawn = calls;
                require(std::equal(words.begin(), words.end(), ram.begin() + (kWords & 0xffffff)),
                        "Arcade setup ROM words were not restored");
                const auto list = items(rdram);
                require(list.size() == 9, "Arcade setup item count");
                require(half(rdram, 0x8009859c) == 52 && half(rdram, 0x8009859e) == 60 &&
                        half(rdram, 0x800985a0) == 268 && half(rdram, 0x800985a2) == 226,
                        "Arcade setup panel bounds");
                require(list[0].kind == 1 && list[0].x == 0 && list[0].y == 144 &&
                        list[0].availability >= 0 && list[0].activate >= 0x80801000 &&
                        list[0].activate < 0x80900000, "START RACE item");
                require(list[0].neighbor == std::array<int, 4>{7, 1, -1, -1}, "START RACE neighbors");
                require(list[1].kind == 1 && list[1].x == -48 && list[1].y == 48 &&
                        list[1].availability >= 0 && list[1].activate >= 0x80801000 &&
                        list[1].activate < 0x80900000, "SERIES row");
                require(list[1].neighbor == std::array<int, 4>{0, 3, -1, -1}, "SERIES neighbors");
                require(list[2].kind == 0 && list[2].x == 48 && list[2].y == 48 &&
                        list[2].choice[0] == (series ? 62 : 61), "SERIES value");
                require(list[3].kind == 1 && list[3].activate == 0x8003da98 && list[3].value == 0x800ce7a4 &&
                        list[3].label == 19 && list[3].x == -48 && list[3].y == 72,
                        "DIFFICULTY item");
                require(list[3].neighbor == std::array<int, 4>{1, 5, -1, -1}, "DIFFICULTY neighbors");
                require(list[4].kind == 0 && list[4].x == 48 && list[4].y == 72 &&
                        list[4].choice[0] == (difficulty ? 21 : 20), "DIFFICULTY value");
                require(list[5].kind == 1 && list[5].x == -48 && list[5].y == 96 &&
                        list[5].availability >= 0 &&
                        list[5].neighbor == std::array<int, 4>{3, 7, -1, -1}, "TIME BONUS row");
                require(list[6].kind == 0 && list[6].x == 48 && list[6].y == 96, "TIME BONUS value");
                require(list[7].kind == 1 && list[7].x == -48 && list[7].y == 120 && list[7].availability >= 0 &&
                        list[7].neighbor == std::array<int, 4>{5, 0, -1, -1}, "WEATHER row");
                require(list[8].kind == 0 && list[8].x == 48 && list[8].y == 120, "WEATHER value");
                std::set<std::string> buttons, values, titles;
                for (const auto& entry : drawn) {
                    if (entry.id == 2) buttons.insert(entry.text);
                    if (entry.id == 3) values.insert(entry.text);
                    if (entry.id == 8) titles.insert(entry.text);
                }
                require(buttons.size() == 5 && buttons.contains("WEATHER") && buttons.contains("START RACE") && buttons.contains("SERIES") &&
                        buttons.contains("DIFFICULTY") && buttons.contains("TIME BONUS"),
                        "Arcade setup button words");
                require(values.size() == (value == 0 && weather == 0 ? 3u : 4u) && values.contains(weather_text[weather]) && values.contains(series ? "PRO SERIES" : "BASIC SERIES") &&
                        values.contains(difficulty ? "EXPERT" : "NOVICE") && values.contains(value_text[value]),
                        "Arcade setup value words");
                require(titles.contains("[ARCADE SETUP["), "Arcade setup title");
                for (const auto& text : buttons)
                    require(text_width(rdram, text) <= text_width(rdram, "STEERING WHEEL"),
                            "Arcade setup button too wide: " + text);
                for (const auto& text : values)
                    require(text_width(rdram, text) <= text_width(rdram, "STEERING WHEEL"),
                            "Arcade setup value too wide: " + text);
            }
        }
    }

    option_values[OPTION_ARCADE_TIME_BONUS] = option_values[OPTION_WEATHER] = 0;
    auto ram = initial;
    auto* rdram = ram.data();
    set_half(rdram, kState, 37);
    set_half(rdram, kState + 2, 37);
    set_half(rdram, 0x80098590, 255);
    set_half(rdram, 0x800ce794, 0);
    set_half(rdram, 0x800ce7a4, 0);
    set_half(rdram, 0x800a3a58, 0);
    set_word(rdram, kGfx, 0x80700000);
    require(uint32_t(call(native_options_frame, ram).r2) == 1, "Arcade setup screen was not drawn");
    const auto redraw = [&]() {
        set_word(rdram, kGfx, 0x80700000);
        require(uint32_t(call(native_options_frame, ram).r2) == 1, "Arcade setup screen was not redrawn");
        return items(rdram);
    };

    set_half(rdram, kItem, 0);
    for (int direction = 0; direction < 4; ++direction) {
        steps.clear();
        require(call(native_options_adjust, ram, direction).r2 == 0 && steps.empty(),
                "START RACE has no choice");
    }
    set_half(rdram, kItem, 1);
    steps.clear();
    require(call(native_options_adjust, ram, 3).r2 == 1 && steps.empty() &&
            half(rdram, 0x800ce794) == 3, "right picks PRO SERIES");
    auto list = redraw();
    require(list[2].choice[0] == 62, "PRO SERIES redraws");
    set_half(rdram, kItem, 1);
    steps.clear();
    require(call(native_options_adjust, ram, 2).r2 == 1 && steps.empty() &&
            half(rdram, 0x800ce794) == 0, "left picks BASIC SERIES");
    list = redraw();
    require(list[2].choice[0] == 61, "BASIC SERIES redraws");
    for (int direction : {0, 1}) {
        set_half(rdram, kItem, 1);
        steps.clear();
        require(call(native_options_adjust, ram, direction).r2 == 0 && steps.empty() &&
                half(rdram, 0x800ce794) == 0, "vertical press does not change the series");
    }
    set_half(rdram, kItem, 3);
    steps.clear();
    require(call(native_options_adjust, ram, 3).r2 == 1 && steps.empty() &&
            half(rdram, 0x800ce7a4) == 1 && half(rdram, 0x800a3a58) == 0,
            "right toggles difficulty to expert");
    list = redraw();
    require(list[4].choice[0] == 21, "EXPERT redraws");
    set_half(rdram, kItem, 3);
    steps.clear();
    require(call(native_options_adjust, ram, 2).r2 == 1 && steps.empty() &&
            half(rdram, 0x800ce7a4) == 0 && half(rdram, 0x800a3a58) == 0,
            "left toggles difficulty back");
    list = redraw();
    require(list[4].choice[0] == 20, "NOVICE redraws");
    for (int direction : {0, 1}) {
        set_half(rdram, kItem, 3);
        steps.clear();
        require(call(native_options_adjust, ram, direction).r2 == 0 && steps.empty() &&
                half(rdram, 0x800ce7a4) == 0, "vertical press does not toggle difficulty");
    }
    set_half(rdram, kItem, 5);
    steps.clear();
    require(call(native_options_adjust, ram, 3).r2 == 1 && steps.size() == 1 &&
            steps[0].first == OPTION_ARCADE_TIME_BONUS && steps[0].second == 1,
            "right steps the Arcade time bonus");
    set_half(rdram, kItem, 5);
    steps.clear();
    require(call(native_options_adjust, ram, 2).r2 == 1 && steps.size() == 1 &&
            steps[0].first == OPTION_ARCADE_TIME_BONUS && steps[0].second == -1,
            "left steps the Arcade time bonus back");
    for (int direction : {0, 1}) {
        set_half(rdram, kItem, 5);
        steps.clear();
        require(call(native_options_adjust, ram, direction).r2 == 0 && steps.empty(),
                "vertical press does not step the Arcade time bonus");
    }
    set_half(rdram, kItem, 7);
    steps.clear();
    require(call(native_options_adjust, ram, 3).r2 == 1 && steps.size() == 1 &&
            steps[0].first == OPTION_WEATHER && steps[0].second == 1, "right steps the weather");
    for (int item : {2, 4, 6, 8}) {
        set_half(rdram, kItem, item);
        for (int direction = 0; direction < 4; ++direction) {
            steps.clear();
            require(call(native_options_adjust, ram, direction).r2 == 0 && steps.empty(),
                    "a value plate is not a choice");
        }
    }
}
#endif
}

int main(int argc, char** argv) {
    require(argc == 2, "usage: test ROM");
    std::ifstream file(argv[1], std::ios::binary);
    const std::vector<uint8_t> rom((std::istreambuf_iterator<char>(file)), {});
    require(rom.size() > kAssetRom + kAssetSize, "ROM size");
    std::vector<uint8_t> initial(0x924000);
    auto* rdram = initial.data();
    for (size_t i = 0; i < sizeof(guest_patch_data); ++i) set_byte(rdram, 0x80801000 + uint32_t(i), int8_t(guest_patch_data[i]));
    for (uint32_t i = 0; i < kAssetSize; ++i) set_byte(rdram, kAsset + i, int8_t(rom[kAssetRom + i]));
    const unsigned count = rom_parity(initial);
#ifndef LAMBO_GUEST_VANILLA
    port_screens(initial);
    port_arcade(initial);
    port_setup(initial);
#endif
    std::cout << "PASS menu item ROM parity: " << count << " frames"
#ifndef LAMBO_GUEST_VANILLA
              << "; port option screens laid out"
#endif
              << '\n';
}
