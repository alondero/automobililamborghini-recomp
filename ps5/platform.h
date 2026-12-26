// What a PS5 program needs from the console before and after it runs.
#pragma once

// Sends stderr to a log file in the program's own folder, or to the console's
// log when that folder cannot be written, and removes the console's splash
// image, which otherwise covers the first frames.
void ps5_platform_start(const char *log_path);

// Writes one line to stderr and, on the console, to the console's log.
__attribute__((format(printf, 1, 2))) void ps5_log(const char *format, ...);
