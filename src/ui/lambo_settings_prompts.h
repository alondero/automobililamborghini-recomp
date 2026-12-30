#ifndef LAMBO_SETTINGS_PROMPTS_H
#define LAMBO_SETTINGS_PROMPTS_H

#include <functional>
#include <string>

namespace lambo::ui {

void open_preset_review_prompt(const std::string& question,
                               const std::string& review_text,
                               const std::function<void()>& apply_action,
                               const std::function<void()>& cancel_action);

// Returns false while another prompt owns the modal surface; callers keep the
// notice queued and retry on a later render pass.
bool show_ray_traced_shadow_feedback(const std::string& message);

} // namespace lambo::ui

#endif
