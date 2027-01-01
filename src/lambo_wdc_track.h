#pragma once

#include "lambo_wdc.h"

namespace lambo::wdc {

// Game-thread operations on the USA Circuit 1 layout. A rejected application
// leaves every guest byte unchanged.
bool apply_course(uint8_t* rdram, const Course& course);
// Imported scenery carries its own lighting, so cars keep the open-road light.
// Circuit 1's turn arrows give way to arrows for the installed road's bends.
void rewrite_waypoint_events(uint8_t* rdram);
bool preview_course(uint8_t* rdram, const Course* course);
void set_runtime_catalog(std::unique_ptr<Catalog> catalog);
// Of the courses that can be raced now; empty without them. After startup, from any thread.
std::vector<std::string> course_titles();
bool take_baseline_warning();
// Whether an imported course has replaced the loaded circuit.
bool course_installed(uint8_t* rdram);
std::string installed_title(uint8_t* rdram); // empty for a circuit of the game
uint32_t active_sky(uint8_t* rdram);
void billboard_viewport(uint8_t* rdram, bool begin);
void draw_actors(uint8_t* rdram, uint32_t segment);
void publish_course_task(uint8_t* rdram, uint32_t root);
// Prepares the scenery for the task about to be drawn. Brightness is
// lambo::config::wdc_scenery_brightness.
bool take_course_task(uint8_t* rdram, uint32_t root, double brightness);

} // namespace lambo::wdc
