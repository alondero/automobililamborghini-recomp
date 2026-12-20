#ifndef LAMBO_SETTINGS_PROMPTS_H
#define LAMBO_SETTINGS_PROMPTS_H

#include <functional>
#include <string>

namespace lambo::ui {

void open_low_hardware_review_prompt(const std::string& review_text,
                                     const std::function<void()>& apply_action,
                                     const std::function<void()>& cancel_action);

} // namespace lambo::ui

#endif
