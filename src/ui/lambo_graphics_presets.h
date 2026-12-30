// The entries of "Graphics preset": what each one changes, and the text that says so.
#pragma once
#include <functional>
#include <string>
#include <vector>

#include "recompui/config.h"

namespace lambo::ui {

inline constexpr uint32_t kKeepGraphicsChoices = 0; // "My settings"

// One row of the review. A row of the Graphics page is staged there, so Discard cancels it.
// The other pages save at once, so their rows wait for the Apply button of Graphics.
struct PresetChange {
    std::string tab, label, text;
    std::string option;                       // Graphics page only
    recomp::config::ConfigValueVariant value; // Graphics page only
    std::function<void()> apply;              // other pages only
};

struct GraphicsPreset {
    uint32_t value;
    const char *key, *name, *question;
    std::vector<PresetChange> changes;
};

std::vector<GraphicsPreset> graphics_presets();
std::string review_text(const GraphicsPreset& preset);
void stage_preset(recomp::config::Config& graphics_page, const GraphicsPreset& preset);
void apply_staged_preset(uint32_t value);

} // namespace lambo::ui
