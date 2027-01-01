#pragma once
// The photo mode's two wishes to the renderer: a picture of the scene without anything on
// top, and a blur around the sharp distance. docs/ghosts-and-replay.md
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

namespace lambo::photo {

std::filesystem::path folder();                     // <data folder>/screenshots
// Lamborghini 2027-01-01 12.34.56.png, and with a number when that exists.
std::string file_name(const std::filesystem::path& folder, std::int64_t now);

// Any thread. The next whole picture is saved, and news() tells how that went.
void take();
bool wanted();
std::string news();                                 // once for each picture; empty when there is none

// The renderer's answer: 8-bit RGBA without gaps, top row first, or nothing when it failed.
// Encodes and writes on a thread of its own.
void deliver(std::vector<std::uint8_t> rgba, int width, int height);
void finish();                                      // waits for the file

// How far the sharp distance is from the camera in metres, and the strength 0 to 1.
struct Blur { float strength = 0, focus = 5; };
void set_blur(Blur blur);
Blur blur();

} // namespace lambo::photo
