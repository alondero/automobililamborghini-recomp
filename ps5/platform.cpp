#include "platform.h"

#include <cstdarg>
#include <cstdio>

#if defined(__PROSPERO__)
#include <ps5platform/klog.h>

// The SDK's headers do not declare these. The Vulkan template for PS5
// (github.com/mihawk-99/PS5_VulkanTemplate, MIT) starts and ends with the same calls.
extern "C" {
int sceSystemServiceHideSplashScreen(void);
int sceSystemServiceLoadExec(const char *path, const char *const *argv);
int sceKernelUsleep(unsigned microseconds);
}

static const char LOG_PREFIX[] = "[lamborghini] ";

void ps5_platform_start(const char *log_path) {
    if (FILE *log = std::fopen(log_path, "w")) {
        std::setvbuf(log, nullptr, _IOLBF, 0);
        // The console refuses dup2, so the stream moves and descriptor 2 does not.
        stderr = log;
    } else {
        ps5_klog_capture_stderr(LOG_PREFIX);
    }
    sceSystemServiceHideSplashScreen();
}

// The startup code calls this after main returns. exit() would end the program
// too, but the console then reports a crash. Closing is asynchronous, so wait.
extern "C" void catchReturnFromMain(int status) {
    ps5_log("finished with status %d", status);
    std::fflush(nullptr);
    sceSystemServiceLoadExec("exit", nullptr);
    for (;;) {
        sceKernelUsleep(100000);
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
