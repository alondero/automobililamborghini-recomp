// SPDX-License-Identifier: GPL-3.0-or-later
// Puts the port's own sounds and the player's volumes on top of the game's mix, for the
// audio sink (lambo_audio.cpp). See docs/environment-audio.md and docs/music.md.
#pragma once
#include <cstddef>
#include <cstdint>

namespace lambo::sound {

// Shares from 0 to 1. The defaults leave the game's sound as it was.
struct Levels {
    float main = 1;
    float engine = 1;      // the port's own engines
};
void set_levels(const Levels& levels); // any thread
Levels levels();

// The replacement music, on the audio thread. Null while the feature is off.
using Mixer = void (*)(std::int16_t* stereo, std::size_t frames, std::uint32_t rate);
void set_music(Mixer mixer);
// Is the game's own mix free of music, so that a tunnel may echo all of it?
void set_game_music_silent(bool silent);

// How much of a tunnel's echo the last buffer held, 0 to 1.
float tunnel_echo();

// Audio thread, stereo in the game's rate: engines, surroundings, achievement sound.
void add_to_game(std::int16_t* stereo, std::size_t frames, std::uint32_t rate, std::uint64_t generation);
// Audio thread, stereo in the device's rate: music, then the main volume.
void finish(std::int16_t* stereo, std::size_t frames, std::uint32_t rate);

} // namespace lambo::sound
