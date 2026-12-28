// SPDX-License-Identifier: GPL-3.0-or-later
// The Mods tab row that downloads and installs the HD texture pack.
#pragma once

namespace recompui {
struct BuiltinMod;
}

namespace lambo::ui {

#if !defined(__ANDROID__) && !defined(__PROSPERO__)
recompui::BuiltinMod create_texture_pack_entry();
#endif
void tick_texture_pack();
void shutdown_texture_pack();

} // namespace lambo::ui
