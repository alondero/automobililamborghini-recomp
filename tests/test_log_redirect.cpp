#include "lambo_log_redirect.h"

#include <atomic>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>

int main() {
    int failures = 0;
    auto expect = [&](bool value, const char* message) {
        if (!value) { std::fprintf(stderr, "%s\n", message); ++failures; }
    };
    const auto path = std::filesystem::temp_directory_path() /
        ("lambo-log-redirect-" + std::to_string(::getpid()) + ".log");
    const int target = ::open("/dev/null", O_WRONLY);

    // Another thread opening files must never be given the descriptor being replaced.
    std::atomic<bool> stop{false};
    std::atomic<bool> stolen{false};
    std::thread opener([&] {
        while (!stop) {
            const int other = ::open("/dev/null", O_RDONLY);
            if (other == target) stolen = true;
            if (other >= 0) ::close(other);
        }
    });
    bool redirected = true;
    for (int i = 0; i < 20000; ++i) redirected &= lambo::log::redirect(target, path.c_str());
    stop = true;
    opener.join();
    expect(redirected, "every redirect succeeds");
    expect(!stolen, "the descriptor is never free during a redirect");

    expect(::write(target, "old", 3) == 3, "the descriptor stays writable");
    expect(lambo::log::redirect(target, path.c_str()) && ::write(target, "new", 3) == 3, "a second start redirects again");
    std::ifstream file(path);
    expect(std::string(std::istreambuf_iterator<char>(file), {}) == "new", "each start replaces the log");
    expect(!lambo::log::redirect(target, "/nonexistent-directory/x.log"), "an unusable path is reported");
    std::filesystem::remove(path);
    return failures ? 1 : 0;
}
