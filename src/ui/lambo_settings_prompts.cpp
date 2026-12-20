#include "lambo_settings_prompts.h"

#include "recompui/recompui.h"

namespace lambo::ui {

void open_low_hardware_review_prompt(const std::string& review_text,
                                     const std::function<void()>& apply_action,
                                     const std::function<void()>& cancel_action) {
    recompui::open_choice_prompt(
        "Apply the low hardware preset?",
        review_text,
        "Apply preset",
        "Cancel",
        apply_action,
        cancel_action,
        recompui::ButtonStyle::Warning,
        recompui::ButtonStyle::Tertiary,
        true);
}

} // namespace lambo::ui
