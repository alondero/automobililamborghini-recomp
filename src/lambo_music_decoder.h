// SPDX-License-Identifier: GPL-3.0-or-later
// Reads WAV, FLAC and Ogg Vorbis files piece by piece. A damaged file ends early; it
// never ends the game. See docs/music.md.
#pragma once
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>

namespace lambo::music {

struct Loop {
    std::uint64_t start = 0, end = 0; // sample frames; an end of 0 is the end of the file
};

class Decoder {
public:
    virtual ~Decoder() = default;
    std::uint32_t rate = 0;
    std::uint64_t length = 0; // frames; 0 when the file does not say
    Loop loop;                // from the file's own marks

    // Writes stereo from -1 to 1 and returns how many frames; 0 is the end.
    virtual std::size_t read(float* stereo, std::size_t frames) = 0;
    virtual bool seek(std::uint64_t frame) = 0;
};

// Null when the file is missing, damaged or of another kind.
std::unique_ptr<Decoder> open(const std::filesystem::path& path);

} // namespace lambo::music
