// What a PS5 program needs from the console before and after it runs.
#pragma once

// Sends stdout and stderr to a log file in the program's own folder, or to the console's
// log when that folder cannot be written, and removes the console's splash
// image, which otherwise covers the first frames.
void ps5_platform_start(const char *log_path);

// Starts the game: makes its data folder, sends messages to a log there and
// makes /app0, the title's own folder, the current one.
#define PS5_DATA_FOLDER "/app0/data"
void ps5_game_start(void);

// Shows a message in the console's own notification area.
void ps5_notify(const char *message);

// Writes one line to stderr and, on the console, to the console's log.
__attribute__((format(printf, 1, 2))) void ps5_log(const char *format, ...);
