// SPDX-License-Identifier: GPL-3.0-or-later
// Game-thread side of the port's sounds: what the cars do, which song the game plays, and
// the settings. See docs/environment-audio.md and docs/music.md.
#pragma once
#include <cstdint>
#include <filesystem>

namespace lambo::sound {

// Once per game update, after the car telemetry of the update.
void tick(std::uint8_t* rdram);
// Must the cartridge stay silent for this sound, because the surroundings replace it?
bool replaces(int sound);
// Where the player's music lives: the folder "music" beside the settings.
std::filesystem::path music_folder();

} // namespace lambo::sound
