#pragma once

#include "lambo_wdc.h"

namespace lambo::wdc {

// Game-thread operations on the USA Circuit 1 layout. A rejected application
// leaves every guest byte unchanged.
bool apply_course(uint8_t* rdram, const Course& course);
bool preview_course(uint8_t* rdram, const Course* course);
void set_runtime_catalog(std::unique_ptr<Catalog> catalog);
bool take_baseline_warning();

} // namespace lambo::wdc
