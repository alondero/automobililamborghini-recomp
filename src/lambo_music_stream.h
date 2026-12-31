// SPDX-License-Identifier: GPL-3.0-or-later
// Plays the player's own recordings in place of the game's songs. A worker thread
// decodes ahead; the audio thread only copies. See docs/music.md.
#pragma once
#include "lambo_music_decoder.h"

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace lambo::music {

// Where a song is heard, and with it the name of its file: menu, results, circuit-1 to circuit-6.
constexpr int kMenu = 0, kResults = 1, kCircuit = 2, kPlaces = 8;
const char* place_name(int place);

struct Entry {
    std::filesystem::path file;
    std::optional<std::uint64_t> loop_start, loop_end; // frames; the file's own marks when absent
    float volume = 1;
};
// The entry for a place: from music.json in the folder when it names one, else a file
// with the place's name. Empty when there is neither.
std::optional<Entry> find(const std::filesystem::path& folder, int place);

class Player {
public:
    Player();
    ~Player(); // after the last mix()

    // Any thread but the audio one. False when the file cannot be played; what was playing goes on.
    bool play(const Entry& entry);
    void stop(); // fades out
    void set_gain(float gain) { gain_.store(gain); }
    bool playing() const { return playing_.load() != 0; }  // falls when a file turns out to hold no sound
    std::uint64_t position() const { return position_.load(); } // frames of the file, as last heard

    // Audio thread: adds stereo. No locks, no memory requests, no file access.
    void mix(std::int16_t* stereo, std::size_t frames, std::uint32_t rate);

private:
    struct Track;
    void work();
    bool fill(Track& track, int pieces); // true when it added something

    std::mutex mutex_; // owned_, songs_, stopping_worker_
    std::condition_variable wake_;
    std::vector<std::unique_ptr<Track>> owned_;
    std::uint64_t songs_ = 0;
    bool stopping_worker_ = false;
    std::atomic<Track*> incoming_{nullptr};
    std::atomic<unsigned> stops_{0};
    std::atomic<float> gain_{1};
    std::atomic<std::uint64_t> playing_{0}; // the number of the song that was asked for, 0 for none
    std::atomic<std::uint64_t> position_{0};
    // Audio thread only.
    Track* active_ = nullptr;
    Track* leaving_ = nullptr;
    unsigned stops_seen_ = 0;
    float smooth_gain_ = -1;
    std::thread worker_;
};

} // namespace lambo::music
