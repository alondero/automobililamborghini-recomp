#pragma once
// Runs the same race again without the menus: from the pause menu, the results or a key.
// docs/quick-restart.md.
#include <cstdint>

namespace lambo::restart {

void request();                       // any thread; the next game update acts on it, or drops it
void drop();                          // game thread: another race starts, so a waiting request is void
bool tick(std::uint8_t* rdram);       // game thread: must the guest start the race again now?
void observe(std::uint8_t* rdram);    // game thread, after the update's race snapshot: writes what a restart left to the log

} // namespace lambo::restart
