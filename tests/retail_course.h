#pragma once
// The port's answers about the course for a test of recovered game code: the game as it was
// shipped, unless the test changes them. src/lambo_course.cpp and src/lambo_records_runtime.cpp
// have the real ones.
#include <cstdint>

#include "recomp.h"

inline int course_mirrored = 0;     // 1 for a mirrored race
inline int course_record = -1;      // the lap to beat, when the port keeps it
inline int course_loaded_record = -1; // the same, known only when the track is loaded
inline int course_laps = 0;         // how many laps the port heard of
inline int course_lap[2] = {};      // the last one: player and ticks
inline int course_lap_counts = 1;   // whether it can beat the record
inline std::uint32_t car_paint = 0;  // the address of a painted car

extern "C" {
void lambo_is_mirrored(std::uint8_t*, recomp_context* ctx) { ctx->r2 = static_cast<gpr>(course_mirrored); }
void lambo_lap_record(std::uint8_t*, recomp_context* ctx) { ctx->r2 = static_cast<gpr>(course_record); }
void lambo_lap_done(std::uint8_t*, recomp_context* ctx) {
    ++course_laps;
    course_lap[0] = static_cast<std::int32_t>(ctx->r4);
    course_lap[1] = static_cast<std::int32_t>(ctx->r5);
    ctx->r2 = static_cast<gpr>(course_lap_counts);
}
void lambo_car_paint(std::uint8_t*, recomp_context* ctx) { ctx->r2 = static_cast<gpr>(static_cast<std::int32_t>(car_paint)); }
void lambo_ghost(std::uint8_t*, recomp_context* ctx) { ctx->r2 = static_cast<gpr>(-1); }
void lambo_watch(std::uint8_t*, recomp_context* ctx) { ctx->f0.u32l = 0; }
void lambo_course_loaded(std::uint8_t*) { course_record = course_loaded_record; }
void lambo_course_view_begin(std::uint8_t*) {}
void lambo_course_views_end(std::uint8_t*) {}
}
