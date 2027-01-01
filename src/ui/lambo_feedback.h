#pragma once
// Joins player one's telemetry, the Driving tab and the devices. docs/force-feedback.md.
namespace recomp::config { class Config; }
namespace lambo::ui {
void add_feedback_options(recomp::config::Config& page);
void read_feedback_options();
// Once per pump, SDL main thread, under frontend_mutex().
void update_feedback();
// Before the program ends: leaves no force behind.
void stop_feedback();
}
