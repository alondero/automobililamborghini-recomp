// Host side of the option rows on the game's own OPTIONS screens.
// See docs/native-options-menu.md. Ids and choice counts: guest/option_ids.h.
#pragma once
#include <cstdint>

namespace lambo::native_options {

// Current value of an option: a choice index, or the number the row prints.
// Unknown ids read as 0.
int32_t value(uint32_t option);
// Whether the row can be changed now. Unavailable rows are greyed.
bool available(uint32_t option);
// Move to the previous (negative) or next choice or number, save it, and apply
// it. Choices wrap; numbers stop at their limits. Runs on the game thread.
void step(uint32_t option, int32_t direction);

// Bit n: the renderer supports ultramodern Antialiasing value n. Published by
// the frontend once the device exists; zero until then.
void set_supported_antialiasing(uint32_t mask);
// Size of the display the window opened on. The window size row skips larger
// sizes: it applies each step at once, and one would push the menu off screen.
void set_display_size(int width, int height);

} // namespace lambo::native_options
