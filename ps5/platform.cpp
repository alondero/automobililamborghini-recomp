#include "platform.h"

#include <cerrno>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <ctime>

#if defined(__PROSPERO__)
#include <ps5platform/klog.h>
#include <sys/stat.h>
#include <unistd.h>

// The SDK's headers do not declare these. The Vulkan template for PS5
// (github.com/mihawk-99/PS5_VulkanTemplate, MIT) starts and ends with the same calls.
extern "C" {
int sceSystemServiceHideSplashScreen(void);
int sceSystemServiceLoadExec(const char *path, const char *const *argv);
int sceKernelUsleep(unsigned microseconds);
int sceKernelSendNotificationRequest(int device, const void *request, size_t size, int blocking);
}

static const char LOG_PREFIX[] = "[lamborghini] ";

void ps5_platform_start(const char *log_path) {
    if (FILE *log = std::fopen(log_path, "w")) {
        std::setvbuf(log, nullptr, _IOLBF, 0);
        // The console refuses dup2, so the stream moves and descriptor 2 does not.
        stderr = log;
        stdout = log;
    } else {
        ps5_klog_capture_stderr(LOG_PREFIX);
    }
    sceSystemServiceHideSplashScreen();
}

void ps5_game_start() {
    // The FTP server is another process, so it needs access to the saves too.
    mkdir(PS5_DATA_FOLDER, 0777);
    chmod(PS5_DATA_FOLDER, 0777);
    ps5_platform_start(PS5_DATA_FOLDER "/console.log");
    if (chdir("/app0") != 0) {
        ps5_log("cannot enter /app0: %s", std::strerror(errno));
    }
}

void ps5_notify(const char *message) {
    struct {
        char header[45];
        char text[3075];
    } request = {};
    std::snprintf(request.text, sizeof(request.text), "%s", message);
    sceKernelSendNotificationRequest(0, &request, sizeof(request), 0);
}

// Ending the process makes the console report a crash, so ask it to close the
// title instead. Closing is asynchronous, so wait.
[[noreturn]] static void close_title(int status) {
    ps5_log("finished with status %d", status);
    std::fflush(nullptr);
    sceSystemServiceLoadExec("exit", nullptr);
    for (;;) {
        sceKernelUsleep(100000);
    }
}

extern "C" {
// The startup code calls this after main returns.
void catchReturnFromMain(int status) { close_title(status); }

// scripts/build_ps5.py links the game's calls to these functions here.
[[noreturn]] void __wrap_exit(int status) { close_title(status); }
[[noreturn]] void __wrap__Exit(int status) { close_title(status); }
[[noreturn]] void __wrap_quick_exit(int status) { close_title(status); }

// The console has no current folder to report, and std::filesystem asks for one.
char *lambo_ps5_getcwd(char *buffer, size_t size) {
    static const char folder[] = "/app0";
    if (!buffer) {
        return strdup(folder);
    }
    if (size < sizeof(folder)) {
        errno = ERANGE;
        return nullptr;
    }
    std::memcpy(buffer, folder, sizeof(folder));
    return buffer;
}

// std::filesystem asks how long a path from getcwd can be.
long lambo_ps5_pathconf(const char *, int name) {
    if (name == _PC_PATH_MAX) {
        return 1024;
    }
    errno = EINVAL;
    return -1;
}

// The console's C library has no timegm. RT64's debug plots call it.
time_t lambo_ps5_timegm(struct tm *time) {
    // Years start in March here, so that the leap day comes last.
    const int64_t months = time->tm_year * int64_t(12) + time->tm_mon - 2;
    const int64_t year = 1900 + (months >= 0 ? months : months - 11) / 12;
    const int64_t month = months - (year - 1900) * 12;
    const int64_t leap_days = year / 4 - year / 100 + year / 400;
    const int64_t days = year * 365 + leap_days + (month * 153 + 2) / 5 + time->tm_mday - 1 - 719468;
    return ((days * 24 + time->tm_hour) * 60 + time->tm_min) * 60 + time->tm_sec;
}
}
#else
void ps5_platform_start(const char *) {}
#endif

void ps5_log(const char *format, ...) {
    char line[512];
    va_list args;
    va_start(args, format);
    std::vsnprintf(line, sizeof(line), format, args);
    va_end(args);
    std::fprintf(stderr, "%s\n", line);
#if defined(__PROSPERO__)
    char record[sizeof(LOG_PREFIX) + sizeof(line) + 1];
    std::snprintf(record, sizeof(record), "%s%s\n", LOG_PREFIX, line);
    sceKernelDebugOutText(0, record);
#endif
}
