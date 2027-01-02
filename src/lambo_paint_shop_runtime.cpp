// The player's garage, and the painted cars that the game draws from.
#include "lambo_paint_shop.h"

#include <algorithm>
#include <cstddef>
#include <fstream>
#include <iterator>
#include <mutex>
#include <unordered_map>

#include "lambo_config.h"
#include "lambo_guest_calls.h"
#include "lambo_log.h"
#include "lambo_race_field.h"
#include "lambo_records.h"
#include "lambo_vehicle.h"
#include "recomp.h"
#include "../guest/car_paint.h"

namespace lambo::paint_shop {
namespace {

// Fragile bridge: the 24 car models of the USA game, CarModel in guest/race_world.h. Words
// at +4 to +16: the pictures, the parts and the menu's drawing list of a car. They are in
// ROM data that never changes. Read on the game thread when it asks, never written. The
// copies are in memory of the port between the race tables and the mod heap
// (docs/race-fields.md); a save state does not hold them, so tick() makes them again.
constexpr std::uint32_t kModels = 0x8013D490u, kModelSize = 0x18, kTexture = 4, kBody = 8, kMenu = 16;
constexpr int kModelCount = 24, kPaints = 3, kPlayers = 4;
constexpr std::uint32_t kPart = 0x20, kMesh = 4, kParts = 5;    // ModelPart
constexpr std::uint32_t kDetail = 0x40, kLists = 0x10, kLevels = 6; // drawing lists by distance
constexpr int kDemo = 4;                                       // a race_mode
constexpr std::uint32_t kGameEnd = 0x80800000u;

// Each player has a few places in turn: the renderer can still read the last one.
constexpr int kTurns = 4;
constexpr std::uint32_t kArea = 0x80940000u, kPlace = 0x10000u;
// A place starts with these, at the same offsets for every car: a save state keeps addresses of them.
constexpr std::uint32_t kStampAt = 0, kTextureAt = 0x40, kWheelAt = 0x80, kBodyAt = 0xC0, kMenuAt = 0x180, kRestAt = 0x190;

// F3DEX commands, by their first byte.
enum : std::uint32_t { kPicture = 0xFD, kTileSize = 0xF2, kRunList = 0x06, kEnd = 0xB8 };
constexpr std::uint32_t kPaletteFormat = 0xFD100000u, kIndexFormat = 0xFD500000u;
constexpr int kLongestList = 512;

struct Place {
    int model = -1;
    Coat coat;
    std::uint32_t stamp = 0, menu = 0;
};
std::array<std::array<Place, kTurns>, kPlayers> places; // game thread
std::array<int, kPlayers> newest{};
std::uint32_t stamps = 0;

std::mutex mutex;
Garage current;                 // under the mutex
bool loaded = false;

std::filesystem::path path() { return lambo::config::app_config_dir() / "garage.json"; }
Garage& open() {
    if (loaded) return current;
    loaded = true;
    std::ifstream file(path(), std::ios::binary);
    const std::string text{std::istreambuf_iterator<char>(file), {}};
    if (const auto saved = Garage::read(text)) current = *saved;
    else if (!text.empty()) LAMBO_LOG_WARN("paint", "garage.json cannot be read; every car has the game's paint\n");
    return current;
}

gpr at(std::uint32_t address) { return static_cast<gpr>(static_cast<std::int32_t>(address)); }
std::uint32_t word(std::uint8_t* rdram, std::uint32_t address) { return static_cast<std::uint32_t>(MEM_W(0, at(address))); }
int half(std::uint8_t* rdram, std::uint32_t address) { return MEM_H(0, at(address)); }
std::uint32_t model_word(std::uint8_t* rdram, int model, std::uint32_t offset) {
    return word(rdram, kModels + std::uint32_t(model) * kModelSize + offset);
}
bool in_game(std::uint32_t address) { return address >= 0x80000400u && address < kGameEnd && address % 4 == 0; }
std::uint32_t place_at(int player, int turn) { return kArea + std::uint32_t(player * kTurns + turn) * kPlace; }

// One picture of a drawing list: which commands name it, and its pixels.
struct Load {
    int palette_command = 0, picture_command = 0;
    std::uint32_t palette = 0, texels = 0;
    Picture picture;
};
std::vector<std::array<std::uint32_t, 2>> commands_of(std::uint8_t* rdram, std::uint32_t list) {
    std::vector<std::array<std::uint32_t, 2>> commands;
    while (in_game(list) && int(commands.size()) < kLongestList) {
        commands.push_back({word(rdram, list), word(rdram, list + 4)});
        if (commands.back()[0] >> 24 == kEnd) return commands;
        list += 8;
    }
    return {};
}
std::vector<Load> loads_of(std::uint8_t* rdram, const std::vector<std::array<std::uint32_t, 2>>& commands) {
    std::vector<Load> loads;
    Load next;
    for (int i = 0; i < int(commands.size()); ++i) {
        const auto [first, second] = commands[std::size_t(i)];
        if (first == kPaletteFormat) { next.palette = second; next.palette_command = i; }
        else if (first == kIndexFormat) { next.texels = second; next.picture_command = i; }
        else if (first >> 24 == kTileSize && in_game(next.palette) && in_game(next.texels)) {
            const int width = int(second >> 14 & 0x3FF) + 1, height = int(second >> 2 & 0x3FF) + 1;
            if (width * height <= 4096) {       // what the console's texture memory holds
                next.picture = {width, height, {}, {}};
                for (std::uint32_t c = 0; c < 16; ++c) next.picture.palette[c] = MEM_HU(c * 2, at(next.palette));
                for (int t = 0; t < width * height; ++t) {
                    const unsigned pair = MEM_BU(t / 2, at(next.texels));
                    next.picture.texels.push_back(std::uint8_t(t % 2 ? pair & 15 : pair >> 4));
                }
                loads.push_back(next);
            }
            next = {};
        }
    }
    return loads;
}

Rgb body_of(std::uint8_t* rdram, int model) {
    static std::array<std::optional<Rgb>, kModelCount> known;
    auto& body = known[std::size_t(model)];
    if (!body) {
        std::vector<Picture> pictures;
        for (Load& load : loads_of(rdram, commands_of(rdram, word(rdram, model_word(rdram, model, kTexture) + kLists)))) pictures.push_back(std::move(load.picture));
        body = body_color(pictures);
    }
    return *body;
}

// Writes one car into one place. Everything that does not change is used where it is.
class Builder {
public:
    Builder(std::uint8_t* rdram, std::uint32_t place, int model, const Coat& coat)
        : rdram(rdram), model_(model), coat_(coat), next_(place + kRestAt), end_(place + kPlace) {}

    bool build(std::uint32_t place, std::uint32_t& menu) {
        const int first = model_ / kPaints * kPaints;
        for (int i = 0, other = 0; i < kPaints; ++i)
            if (first + i != model_) others_[std::size_t(other++)] = first + i;
        const std::uint32_t texture = model_word(rdram, model_, kTexture), body = model_word(rdram, model_, kBody);
        if (!in_game(texture) || !in_game(body)) return false;
        for (std::uint32_t offset = 0; offset < kDetail; offset += 4) put(place + kTextureAt + offset, word(rdram, texture + offset));
        for (std::uint32_t level = 0; level < kLevels; ++level) {
            const std::uint32_t from = texture + kLists + level * 4;
            put(place + kTextureAt + kLists + level * 4, copy(word(rdram, from), [&](int other) { return word(rdram, model_word(rdram, other, kTexture) + kLists + level * 4); }));
        }
        for (std::uint32_t offset = 0; offset < kParts * kPart; offset += 4) put(place + kBodyAt + offset, word(rdram, body + offset));
        const std::uint32_t wheel = word(rdram, body + kMesh);  // the same for all four
        if (coat_.own && coat_.wheels != Wheels::Original && in_game(wheel)) {
            for (std::uint32_t offset = 0; offset < kDetail; offset += 4) put(place + kWheelAt + offset, word(rdram, wheel + offset));
            for (std::uint32_t level = 0; level < kLevels; ++level)
                put(place + kWheelAt + kLists + level * 4, copy_wheel(word(rdram, wheel + kLists + level * 4)));
            for (std::uint32_t part = 0; part < 4; ++part)
                if (word(rdram, body + part * kPart + kMesh) == wheel) put(place + kBodyAt + part * kPart + kMesh, place + kWheelAt);
        }
        menu = copy(model_word(rdram, model_, kMenu), [&](int other) { return model_word(rdram, other, kMenu); });
        return !full_;
    }

private:
    void put(std::uint32_t address, std::uint32_t value) { MEM_W(0, at(address)) = static_cast<std::int32_t>(value); }
    std::uint32_t take(std::uint32_t size) {
        const std::uint32_t start = next_;
        next_ += (size + 7) & ~7u;
        full_ |= next_ > end_;
        return full_ ? 0 : start;
    }
    std::uint32_t write(const std::vector<std::array<std::uint32_t, 2>>& commands) {
        const std::uint32_t list = take(std::uint32_t(commands.size()) * 8);
        if (!list) return 0;
        for (std::uint32_t i = 0; i < commands.size(); ++i)
            for (std::uint32_t half = 0; half < 2; ++half) put(list + i * 8 + half * 4, commands[i][half]);
        return list;
    }
    void name(std::vector<std::array<std::uint32_t, 2>>& commands, const Load& load, const Picture& picture) {
        auto& [palette, texels] = pictures_[std::uint64_t(load.palette) << 32 | load.texels];
        if (!palette) {
            palette = take(32);
            texels = take(std::uint32_t(picture.texels.size()) / 2);
            if (full_) return;
            for (std::uint32_t c = 0; c < 16; ++c) MEM_H(c * 2, at(palette)) = static_cast<std::int16_t>(picture.palette[c]);
            for (std::uint32_t t = 0; t + 1 < picture.texels.size(); t += 2)
                MEM_B(t / 2, at(texels)) = static_cast<std::int8_t>(picture.texels[t] << 4 | picture.texels[t + 1]);
        }
        commands[std::size_t(load.palette_command)][1] = palette;
        commands[std::size_t(load.picture_command)][1] = texels;
    }
    // A list with the car's own colours. Without a coat of its own the list is the game's.
    template<class Other> std::uint32_t copy(std::uint32_t list, Other other_list) {
        if (!coat_.own) return list;
        if (const auto known = lists_.find(list); known != lists_.end()) return known->second;
        auto commands = commands_of(rdram, list);
        const auto loads = loads_of(rdram, commands);
        if (loads.empty()) return lists_[list] = list;
        std::array<std::vector<Load>, 2> others;
        for (std::size_t i = 0; i < 2; ++i) others[i] = loads_of(rdram, commands_of(rdram, other_list(others_[i])));
        for (std::size_t i = 0; i < loads.size() && !full_; ++i) {
            std::array<Paint, 2> paints{};
            for (std::size_t o = 0; o < 2; ++o)
                paints[o] = {others[o].size() == loads.size() ? &others[o][i].picture : nullptr, body_of(rdram, others_[o])};
            name(commands, loads[i], repaint({&loads[i].picture, body_of(rdram, model_)}, paints, coat_.color));
        }
        return lists_[list] = write(commands);
    }
    // The wheel's lists run another list, which loads its picture.
    std::uint32_t copy_wheel(std::uint32_t list, int depth = 0) {
        if (const auto known = lists_.find(list); known != lists_.end()) return known->second;
        auto commands = commands_of(rdram, list);
        bool changed = false;
        for (const Load& load : loads_of(rdram, commands)) {
            name(commands, load, repaint_wheel(load.picture, coat_.wheels));
            changed = true;
        }
        for (auto& [first, second] : commands)
            if (first == kRunList << 24 && depth < 2)
                if (const std::uint32_t inner = copy_wheel(second, depth + 1); inner != second) { second = inner; changed = true; }
        return lists_[list] = changed ? write(commands) : list;
    }

    std::uint8_t* rdram;
    int model_;
    Coat coat_;
    std::uint32_t next_, end_;
    std::array<int, 2> others_{};
    std::unordered_map<std::uint32_t, std::uint32_t> lists_;
    std::unordered_map<std::uint64_t, std::array<std::uint32_t, 2>> pictures_;
    bool full_ = false;
};

int category_of(std::uint8_t* rdram, int model) { return half(rdram, kModels + std::uint32_t(model) * kModelSize) & 7; }
Coat coat_for(std::uint8_t* rdram, int model) {
    std::lock_guard lock(mutex);
    return open().cars[std::size_t(category_of(rdram, model))];
}

bool make(std::uint8_t* rdram, int player, int turn, int model, const Coat& coat) {
    const std::uint32_t base = place_at(player, turn);
    Place& place = places[std::size_t(player)][std::size_t(turn)];
    place = {};
    std::uint32_t menu = 0;
    if (!Builder(rdram, base, model, coat).build(base, menu)) {
        LAMBO_LOG_WARN("paint", "car %d does not fit and keeps the game's paint\n", model);
        return false;
    }
    place = {model, coat, ++stamps, menu};
    MEM_W(kStampAt, at(base)) = static_cast<std::int32_t>(place.stamp);
    return true;
}
bool whole(std::uint8_t* rdram, int player, int turn) {
    const Place& place = places[std::size_t(player)][std::size_t(turn)];
    return place.stamp != 0 && word(rdram, place_at(player, turn) + kStampAt) == place.stamp;
}

// The place that an address of a painted car is in, or -1.
int place_of(std::uint32_t address) {
    return address >= kArea && address < kArea + kPlayers * kTurns * kPlace ? int((address - kArea) / kPlace) : -1;
}

// The newest place of this player with this car and coat.
int painted(std::uint8_t* rdram, int player, int model, const Coat& coat) {
    int& turn = newest[std::size_t(player)];
    const Place& last = places[std::size_t(player)][std::size_t(turn)];
    if (whole(rdram, player, turn) && last.model == model && last.coat == coat) return turn;
    turn = (turn + 1) % kTurns;
    return make(rdram, player, turn, model, coat) ? turn : -1;
}

} // namespace

Garage garage() {
    std::lock_guard lock(mutex);
    return open();
}

void set_garage(const Garage& garage) {
    std::lock_guard lock(mutex);
    if (open() == garage) return;
    current = garage;
    if (const std::string problem = records::save_text(path(), current.write()); !problem.empty())
        LAMBO_LOG_WARN("paint", "%s\n", problem.c_str());
}

void forget() {
    std::lock_guard lock(mutex);
    current = {};
    loaded = false;
    places = {};
    newest = {};
}

Shine shine(std::uint8_t* rdram, int object) {
    if (object < 0 || object >= LAMBO_VEHICLE_CAPACITY) return {};
    const int place = place_of(word(rdram, LAMBO_VEHICLE_BASE + std::uint32_t(object) * sizeof(LamboVehicleRecord) + offsetof(LamboVehicleRecord, model)));
    return place < 0 ? Shine{} : shine_of(places[std::size_t(place / kTurns)][std::size_t(place % kTurns)].coat);
}

// A save state that was loaded can name a car that is not there, or another one.
void tick(std::uint8_t* rdram) {
    const int players = std::min(half(rdram, LAMBO_GUEST_PLAYER_COUNT_ADDR), kPlayers);
    for (int player = 0; player < players; ++player) {
        const int object = half(rdram, LAMBO_FIELD_BODIES + std::uint32_t(player + 1) * 2);
        if (object < 0 || object >= LAMBO_VEHICLE_CAPACITY) continue;
        const int place = place_of(word(rdram, LAMBO_VEHICLE_BASE + std::uint32_t(object) * sizeof(LamboVehicleRecord) + offsetof(LamboVehicleRecord, model)));
        const int model = half(rdram, LAMBO_GUEST_PLAYER_MODEL_CURSOR_ADDR + std::uint32_t(player) * LAMBO_GUEST_PLAYER_MODEL_CURSOR_STRIDE);
        if (place < 0 || place / kTurns != player || model < 0 || model >= kModelCount) continue;
        if (half(rdram, LAMBO_GUEST_GAME_STATE_ADDR) != 8) continue;
        const int turn = place % kTurns;
        if (!whole(rdram, player, turn) || places[std::size_t(player)][std::size_t(turn)].model != model)
            make(rdram, player, turn, model, coat_for(rdram, model));
    }
}

} // namespace lambo::paint_shop

// Player from 0, model and enum car_paint_part in a0 to a2; the address, or 0, in v0.
extern "C" void lambo_car_paint(std::uint8_t* rdram, recomp_context* ctx) {
    using namespace lambo::paint_shop;
    const int player = static_cast<std::int32_t>(ctx->r4), model = static_cast<std::int32_t>(ctx->r5), part = static_cast<std::int32_t>(ctx->r6);
    ctx->r2 = 0;
    if (player < 0 || player >= kPlayers || model < 0 || model >= kModelCount) return;
    if (part != CAR_PAINT_MENU && half(rdram, LAMBO_GUEST_RACE_MODE_ADDR) == kDemo) return;
    const Coat coat = coat_for(rdram, model);
    if (!coat.own) return;
    const int turn = painted(rdram, player, model, coat);
    if (turn < 0) return;
    const std::uint32_t base = place_at(player, turn);
    ctx->r2 = at(part == CAR_PAINT_TEXTURE ? base + kTextureAt : part == CAR_PAINT_BODY ? base + kBodyAt : places[std::size_t(player)][std::size_t(turn)].menu);
}
