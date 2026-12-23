// The Miyoo port's race field and draw distance against the desktop's: the same random race state is given to both, and
// every answer and every byte of N64 RAM must match. The desktop code runs on its own buffer; the Miyoo code on the
// fixed address its runtime uses. tests/test_miyoo_enhance.py builds it with a small recomp.h of its own.
#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <sys/mman.h>
#include <vector>
#include "recomp.h"
extern "C" {
#include "hh_drawdist.h"
#include "hh_racefield.h"
#include "hh_xram.h"
void lambo_field_prepare(uint8_t*);
void lambo_field_count(uint8_t*);
int lambo_field_roster(uint8_t*);
void lambo_field_grid_begin(uint8_t*);
int lambo_field_start_record(uint8_t*, int, int);
void lambo_field_grid_end(uint8_t*);
void lambo_field_restart(uint8_t*);
uint32_t lambo_field_digit_texture(uint8_t*, int, uint32_t);
void lambo_no_lod_draw_distance(uint8_t*);
uint32_t lambo_no_lod_pvs_entry(uint8_t*, uint32_t, uint32_t);
uint32_t lambo_no_lod_pvs_more(uint8_t*, uint32_t, uint32_t);
uint32_t lambo_no_lod_seg_list_clamp(uint8_t*, uint32_t);
extern const uint8_t* hh_rom;
const uint8_t* hh_rom;
}

namespace {
int cars = 6;
bool lod_off = false;
double distance = 1.0;
}
namespace lambo::config {
int race_cars() { return cars; }
bool no_lod() { return lod_off; }
bool no_lod_circuit(int circuit) { return circuit >= 0 && circuit < 3; }
double draw_distance(int) { return distance; }
}
// The desktop also rewrites the view cone for its wider field of view. Without one it writes back what is there.
extern "C" unsigned long long lambo_camera_view_cone_cos_bits(uint8_t* rdram) {
    unsigned hi, lo;
    std::memcpy(&hi, rdram + 0x8D8C0, 4);
    std::memcpy(&lo, rdram + 0x8D8C4, 4);
    std::memcpy(rdram + 0x8D8C8, &hi, 4);
    std::memcpy(rdram + 0x8D8CC, &lo, 4);
    return static_cast<unsigned long long>(hi) << 32 | lo;
}

int main() {
    auto* host = static_cast<uint8_t*>(mmap(reinterpret_cast<void*>(uintptr_t{HH_RDRAM}), HH_RDRAM_SIZE,
        PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0));
    assert(host == reinterpret_cast<uint8_t*>(uintptr_t{HH_RDRAM}));
    std::vector<uint8_t> memory(HH_RDRAM_SIZE);
    uint8_t* desk = memory.data();
    std::mt19937 random(20261223);
    auto pick = [&](int low, int high) { return static_cast<int>(random() % (high - low + 1)) + low; };
    auto put16 = [&](uint32_t a, int v) { hh_wr16(a, v); std::memcpy(desk + ((a ^ 2) - HH_RDRAM), host + ((a ^ 2) - HH_RDRAM), 2); };
    auto put32 = [&](uint32_t a, uint32_t v) { hh_wr32(a, v); std::memcpy(desk + (a - HH_RDRAM), host + (a - HH_RDRAM), 4); };
    auto same = [&] { return std::memcmp(host, desk, HH_RDRAM_SIZE) == 0; };

    for (uint32_t a = 0; a < 0x2800; a += 4) put32(0x8013F820u + a, random());
    for (int digit = -1; digit <= 10; ++digit)
        assert(hh_field_digit_texture(digit, 0x80123400u) == lambo_field_digit_texture(desk, digit, 0x80123400u));
    assert(same());

    constexpr uint32_t header = 0x80200000u;
    int resized = 0;
    for (int race = 0; race < 400; ++race) {
        cars = pick(1, 17);
        put16(0x800CE6A4u, pick(0, 3) ? 1 : pick(0, 4)); // players
        put16(0x800CE6B4u, pick(0, 5));                  // mode
        put16(0x800CE6BAu, pick(0, 3));                  // round
        put16(0x800CE7ACu, 6);
        put16(0x800CE7E8u, pick(-1, 24));                // the player's model
        put16(0x800CE7A8u, pick(0, 1));                  // direction
        put32(0x80098238u, header);
        for (uint32_t a = 0; a < 0x400; a += 4) put32(header + a, static_cast<uint32_t>(pick(-200000, 200000)));
        for (int i = 0; i < 16; ++i) put32(header + 0x14 + i * 28 + 12, static_cast<uint32_t>(pick(-360, 360)));
        if (pick(0, 3) == 0) { hh_field_restart(); lambo_field_restart(desk); }
        hh_field_prepare(); lambo_field_prepare(desk);
        assert(same());
        hh_field_count(cars); lambo_field_count(desk);
        assert(same());
        const int roster = hh_field_roster();
        assert(roster == lambo_field_roster(desk) && same());
        resized += roster;
        hh_field_grid_begin(); lambo_field_grid_begin(desk);
        for (int entrant = 0; entrant < static_cast<int16_t>(hh_rd16(0x800CE7ACu)); ++entrant) {
            assert(hh_field_start_record(entrant, entrant + 3) == lambo_field_start_record(desk, entrant, entrant + 3));
            assert(same());
        }
        hh_field_grid_end(); lambo_field_grid_end(desk);
        assert(same() && hh_rd32(0x80098238u) == header);
    }
    assert(resized > 80);

    assert(hh_field_setting(nullptr) == 6 && hh_field_setting("") == 6 && hh_field_setting("1") == 6);
    assert(hh_field_setting("17") == 6 && hh_field_setting("8x") == 6 && hh_field_setting("16") == 16);
    assert(hh_drawdist_setting(nullptr) == 1.0f && hh_drawdist_setting("0.5") == 1.0f && hh_drawdist_setting("nan") == 1.0f);
    assert(hh_drawdist_setting("0") == 0.0f && hh_drawdist_setting("1.5") == 1.5f && hh_drawdist_setting("99") == 10.0f);

    // Without a longer distance the desktop writes the ROM's table: that is the cartridge image here.
    std::vector<uint8_t> rom(0x90000);
    hh_rom = rom.data();
    lambo_no_lod_draw_distance(desk);
    for (uint32_t a = 0x88FD0; a < 0x88FD0 + 120; ++a) rom[a - 0x400 + 0x1000] = desk[a ^ 3];

    constexpr uint32_t rows = 0x80210000u, segments = 0x80220000u;
    int longest = 0;
    const double distances[] = {1.0, 1.5, 2.0, 0.0};
    for (int walk = 0; walk < 1000; ++walk) {
        const int count = pick(1, 201);
        distance = distances[pick(0, 3)];
        lod_off = distance != 1.0;
        put16(0x800CE794u, pick(-1, 6));                         // circuit
        put16(0x800BF1CCu, pick(0, 9) ? pick(0, count - 1) : pick(-1, count)); // the camera's segment
        put32(0x800CE678u, pick(0, 20) ? rows : rows + 20);
        put32(0x800BF1D0u, pick(0, 20) ? segments : 0);
        put32(0x80098238u, pick(0, 20) ? header : 0);
        put32(header + 4, rows);
        put32(header + 8, rows + count * 20 + (pick(0, 20) ? 0 : 4));
        for (int i = 0; i < count * 10; ++i) put16(rows + i * 2, pick(0, 2) ? pick(0, count + 1) : -1);
        for (int i = 0; i < count; ++i) put32(segments + i * 64 + 4, pick(0, 6) ? 0x80300000u : 0);
        hh_drawdist_begin(static_cast<float>(distance)); lambo_no_lod_draw_distance(desk);
        assert(same());
        int slot = 0;
        for (bool more = true; more; ++slot) {
            const int authored = pick(-1, count);
            assert(hh_drawdist_row_entry(authored, slot) == static_cast<int32_t>(lambo_no_lod_pvs_entry(desk, authored, slot)));
            const int next = hh_drawdist_row_more(slot + 1 < 10, slot + 1);
            assert(next == static_cast<int>(lambo_no_lod_pvs_more(desk, slot + 1 < 10, slot + 1)));
            assert(hh_drawdist_drawn_slot(slot) == lambo_no_lod_seg_list_clamp(desk, slot));
            more = next != 0;
        }
        if (slot > longest) longest = slot;
        assert(same());
    }
    assert(longest > 150 && longest <= 200);
    std::puts("miyoo enhancements: match the desktop's");
    return 0;
}
