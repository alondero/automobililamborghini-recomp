#include "lambo_settings_prompts.h"

#include "recompui/recompui.h"

namespace lambo::ui {

void open_preset_review_prompt(const std::string& question,
                               const std::string& review_text,
                               const std::function<void()>& apply_action,
                               const std::function<void()>& cancel_action) {
    recompui::open_choice_prompt(
        question,
        review_text,
        "Apply preset",
        "Cancel",
        apply_action,
        cancel_action,
        recompui::ButtonStyle::Warning,
        recompui::ButtonStyle::Tertiary,
        true);
}

bool show_ray_traced_shadow_feedback(const std::string& message) {
    if (recompui::is_prompt_open()) return false;
    recompui::open_info_prompt(
        "Ray-traced shadows not active",
        message,
        "OK",
        [] {},
        recompui::ButtonStyle::Warning);
    return true;
}

} // namespace lambo::ui
