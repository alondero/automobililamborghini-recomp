// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <functional>
#include <string>

namespace lambo::ui {

// Opens a keyboard that a controller can type on, for consoles with no other way
// to enter a name. `commit` receives the text when the player chooses Done.
void open_name_keyboard(const std::string& current, std::function<void(const std::string&)> commit);

} // namespace lambo::ui
