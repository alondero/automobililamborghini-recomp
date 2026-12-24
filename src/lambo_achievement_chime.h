// SPDX-License-Identifier: GPL-3.0-or-later
// The achievement sound: a short bell arpeggio, synthesized so that the port ships
// no recording. play() is safe from any thread; mix() belongs to the audio thread.
#ifndef LAMBO_ACHIEVEMENT_CHIME_H
#define LAMBO_ACHIEVEMENT_CHIME_H

#include <cstddef>
#include <cstdint>

namespace lambo::achievements::chime {

void play();
// Adds the sound to interleaved 16-bit stereo. Does nothing while it is silent.
void mix(int16_t* stereo, size_t frames, uint32_t rate);

} // namespace lambo::achievements::chime

#endif
