// SPDX-License-Identifier: GPL-3.0-or-later
#include "lambo_music_stream.h"
#include "lambo_log.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>

#include "json/json.hpp"

namespace lambo::music {
namespace {
constexpr std::size_t kRing = 1 << 16, kPiece = 4096; // frames: more than a second ahead at 48 kHz
constexpr double kFadeIn = 0.008, kFadeOut = 0.45, kGainTime = 0.03;

std::filesystem::path path_of(const std::string& utf8) {
    return std::filesystem::path(std::u8string(utf8.begin(), utf8.end()));
}
// Only files inside the folder: a downloaded pack must not name others.
bool inside(const std::filesystem::path& path) {
    if (path.empty() || path.is_absolute() || path.has_root_path()) return false;
    return std::none_of(path.begin(), path.end(), [](const auto& part) { return part == ".."; });
}
std::optional<std::uint64_t> frames(const nlohmann::json& entry, const char* key) {
    const auto found = entry.find(key);
    return found != entry.end() && found->is_number_unsigned() ? std::optional(found->get<std::uint64_t>()) : std::nullopt;
}
}

const char* place_name(int place) {
    constexpr const char* kNames[kPlaces] = {"menu", "results", "circuit-1", "circuit-2", "circuit-3", "circuit-4", "circuit-5", "circuit-6"};
    return place >= 0 && place < kPlaces ? kNames[place] : "";
}

std::optional<Entry> find(const std::filesystem::path& folder, int place) {
    const std::string name = place_name(place);
    if (name.empty()) return std::nullopt;
    std::error_code error;
    const auto list = folder / "music.json";
    if (std::filesystem::is_regular_file(list, error)) {
        std::ifstream stream(list);
        const auto json = nlohmann::json::parse(stream, nullptr, false, true);
        if (json.is_discarded() || !json.is_object()) LAMBO_LOG_WARN("music", "music.json is not valid JSON\n");
        else if (const auto found = json.find(name); found != json.end()) {
            Entry entry;
            std::string file;
            if (found->is_string()) file = found->get<std::string>();
            else if (found->is_object()) {
                if (const auto it = found->find("file"); it != found->end() && it->is_string()) file = it->get<std::string>();
                entry.loop_start = frames(*found, "loop_start");
                entry.loop_end = frames(*found, "loop_end");
                if (const auto it = found->find("volume"); it != found->end() && it->is_number())
                    entry.volume = std::clamp(it->get<float>(), 0.0f, 2.0f);
            }
            const auto path = path_of(file);
            if (inside(path)) {
                entry.file = folder / path;
                return entry;
            }
            LAMBO_LOG_WARN("music", "music.json: \"%s\" needs a file inside the music folder\n", name.c_str());
        }
    }
    for (const char* ending : {".ogg", ".flac", ".wav"})
        if (auto file = folder / (name + ending); std::filesystem::is_regular_file(file, error)) return Entry{file, {}, {}, 1};
    return std::nullopt;
}

struct Player::Track {
    std::unique_ptr<Decoder> decoder;
    Loop loop;
    float volume = 1;
    std::uint64_t number = 0;       // counts the songs of this player
    unsigned stops = 0;             // stops before this song started; a later one is its own
    // Worker thread.
    std::uint64_t decoded = 0;      // place in the file
    std::uint64_t this_time = 0;    // frames since the last start or loop
    // One writer and one reader: the worker adds behind `written`, the audio thread takes from `taken`.
    std::vector<float> ring = std::vector<float>(kRing * 2);
    std::vector<std::uint64_t> place = std::vector<std::uint64_t>(kRing / 1024 + 1); // of each 1024 frames; a ring that starts inside one touches one more
    std::atomic<std::uint64_t> written{1}, taken{0}; // the cubic starts one silent frame early
    std::atomic<bool> failed{false}, done{false};
    // Audio thread.
    double part = 0;                // between two frames
    double fade = 0;
};

Player::Player() : worker_([this] { work(); }) {}

Player::~Player() {
    {
        std::lock_guard lock(mutex_);
        stopping_worker_ = true;
    }
    wake_.notify_all();
    worker_.join();
}

bool Player::play(const Entry& entry) {
    auto track = std::make_unique<Track>();
    track->decoder = open(entry.file);
    if (!track->decoder) {
        LAMBO_LOG_WARN("music", "cannot play %s\n", entry.file.filename().string().c_str());
        return false;
    }
    track->loop = track->decoder->loop;
    if (entry.loop_start) track->loop.start = *entry.loop_start;
    if (entry.loop_end) track->loop.end = *entry.loop_end;
    const std::uint64_t length = track->decoder->length;
    if (length && track->loop.end > length) track->loop.end = length;
    if (track->loop.end ? track->loop.start >= track->loop.end : length && track->loop.start >= length) track->loop = {};
    track->volume = entry.volume;
    // The first piece here, so that a file without sound is refused at once.
    track->stops = stops_.load();
    if (!fill(*track, 2)) {
        LAMBO_LOG_WARN("music", "%s holds no sound\n", entry.file.filename().string().c_str());
        return false;
    }
    Track* next = track.get();
    {
        std::lock_guard lock(mutex_);
        next->number = ++songs_;
        owned_.push_back(std::move(track));
        playing_.store(next->number);
        // One that the audio thread never saw can go at once.
        if (Track* unheard = incoming_.exchange(next)) unheard->done.store(true);
    }
    wake_.notify_all();
    return true;
}

void Player::stop() {
    playing_.store(0);
    if (Track* unheard = incoming_.exchange(nullptr)) unheard->done.store(true);
    stops_.fetch_add(1);
}

bool Player::fill(Track& track, int pieces) {
    bool added = false;
    std::uint64_t written = track.written.load(std::memory_order_relaxed);
    while (pieces-- > 0 && !track.failed.load() && kRing - (written - track.taken.load(std::memory_order_acquire)) >= kPiece) {
        const std::size_t at = std::size_t(written % kRing);
        std::size_t want = std::min(kPiece, kRing - at);
        if (track.loop.end) want = std::size_t(std::min<std::uint64_t>(want, track.loop.end - std::min(track.loop.end, track.decoded)));
        const std::size_t got = want ? track.decoder->read(track.ring.data() + 2 * at, want) : 0;
        if (got) {
            for (std::uint64_t block = (written + 1023) / 1024; block * 1024 < written + got; ++block)
                track.place[std::size_t(block % track.place.size())] = track.decoded + (block * 1024 - written);
            track.decoded += got;
            track.this_time += got;
            written += got;
            track.written.store(written, std::memory_order_release);
            added = true;
            continue;
        }
        // The end, or the loop's: back to its start. A loop that yields nothing has failed.
        if (track.this_time == 0 || !track.decoder->seek(track.loop.start)) track.failed.store(true);
        track.decoded = track.loop.start;
        track.this_time = 0;
    }
    return added;
}

void Player::work() {
    std::unique_lock lock(mutex_);
    while (!stopping_worker_) {
        std::erase_if(owned_, [](const auto& track) { return track->done.load(std::memory_order_acquire); });
        std::vector<Track*> tracks;
        for (const auto& track : owned_) tracks.push_back(track.get());
        lock.unlock(); // only this thread removes tracks
        for (Track* track : tracks) fill(*track, int(kRing / kPiece));
        lock.lock();
        if (stopping_worker_) break;
        if (owned_.empty()) wake_.wait(lock, [this] { return stopping_worker_ || !owned_.empty(); });
        else wake_.wait_for(lock, std::chrono::milliseconds(60));
    }
}

void Player::mix(std::int16_t* stereo, std::size_t frames, std::uint32_t rate) {
    if (!stereo || rate < 8000) return;
    const auto let_go = [](Track*& track) { if (track) track->done.store(true, std::memory_order_release); track = nullptr; };
    const auto leave = [&] { let_go(leaving_); leaving_ = active_; active_ = nullptr; };
    if (Track* next = incoming_.exchange(nullptr)) {
        leave();
        active_ = next;
        stops_seen_ = next->stops;
    }
    if (const unsigned stops = stops_.load(); stops != stops_seen_) {
        stops_seen_ = stops;
        leave();
    }
    if (!active_ && !leaving_) return;
    const float target = std::clamp(gain_.load(), 0.0f, 1.0f), slew = float(1 - std::exp(-1 / (kGainTime * rate)));
    if (smooth_gain_ < 0) smooth_gain_ = target;

    const auto add = [&](Track& track, bool out, float gain_from) {
        float gain = gain_from;
        const double step = double(track.decoder->rate) / rate;
        const double change = out ? -1 / (kFadeOut * rate) : 1 / (kFadeIn * rate);
        std::uint64_t at = track.taken.load(std::memory_order_relaxed);
        const std::uint64_t end = track.written.load(std::memory_order_acquire);
        bool goes_on = true;
        for (std::size_t i = 0; i < frames; ++i) {
            if (!out) gain += (target - gain) * slew;
            track.fade = std::clamp(track.fade + change, 0.0, 1.0);
            if (out && track.fade == 0) { goes_on = false; break; }
            if (at + 3 >= end) { goes_on = !track.failed.load(); break; } // the worker is late: silence, and no jump
            const float t = float(track.part), level = gain * float(track.fade) * track.volume * 32767.0f;
            for (int c = 0; c < 2; ++c) {
                const auto point = [&](std::uint64_t n) { return track.ring[std::size_t((at + n) % kRing) * 2 + std::size_t(c)]; };
                const float a = point(0), b = point(1), d = point(2), e = point(3);
                // A cubic through four frames; at t = 0 it is frame b itself.
                const float value = b + 0.5f * t * (d - a + t * (2 * a - 5 * b + 4 * d - e + t * (3 * (b - d) + e - a)));
                auto& sample = stereo[2 * i + std::size_t(c)];
                sample = std::int16_t(std::lround(std::clamp(float(sample) + value * level, -32768.0f, 32767.0f)));
            }
            track.part += step;
            const auto whole = std::uint64_t(track.part);
            track.part -= double(whole);
            at = std::min(at + whole, end);
        }
        const std::uint64_t known = std::min(at, end - 1); // the worker may be writing the next one
        if (!out) position_.store(track.place[std::size_t(known / 1024 % track.place.size())] + known % 1024);
        // The worker may write over everything before this, so it comes after the last look.
        track.taken.store(at, std::memory_order_release);
        return goes_on;
    };
    if (leaving_ && !add(*leaving_, true, smooth_gain_)) let_go(leaving_);
    if (active_ && !add(*active_, false, smooth_gain_)) {
        // The next song may have been asked for in the meantime.
        std::uint64_t own = active_->number;
        playing_.compare_exchange_strong(own, 0);
        let_go(active_);
    }
    smooth_gain_ += (target - smooth_gain_) * float(1 - std::exp(-double(frames) / (kGainTime * rate)));
}

} // namespace lambo::music
