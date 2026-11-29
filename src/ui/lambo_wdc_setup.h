#pragma once

namespace recompui { class Label; }

namespace lambo::ui {

void initialize_wdc_setup(recompui::Label* status);
void open_wdc_setup();
void tick_wdc_setup();
bool wdc_setup_busy();
void shutdown_wdc_setup();

} // namespace lambo::ui
