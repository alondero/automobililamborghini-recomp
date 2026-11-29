#pragma once

namespace recompui {
struct BuiltinMod;
}

namespace lambo::ui {

#if !defined(__ANDROID__)
recompui::BuiltinMod create_wdc_mod_entry();
#endif
void tick_wdc_setup();
bool wdc_setup_busy();
void shutdown_wdc_setup();

} // namespace lambo::ui
