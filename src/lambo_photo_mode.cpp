#include "lambo_photo_mode.h"

#include <algorithm>
#include <atomic>
#include <ctime>
#include <fstream>
#include <future>
#include <mutex>
#include <system_error>
#include <utility>

#include "lambo_config.h"
#include "lambo_log.h"
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb/stb_image_write.h"

namespace lambo::photo {
namespace {
std::atomic<bool> asked{false};
std::mutex mutex;
std::string result;
std::future<void> writing;
std::atomic<float> strength{0}, focus{5};

void tell(std::string text) {
    std::lock_guard lock(mutex);
    result = std::move(text);
}
} // namespace

std::filesystem::path folder() { return config::app_config_dir() / "screenshots"; }

std::string file_name(const std::filesystem::path& folder, std::int64_t now) {
    const std::time_t time = std::time_t(now);
    std::tm parts{};
#if defined(_WIN32)
    localtime_s(&parts, &time);
#else
    localtime_r(&time, &parts);
#endif
    char text[64];
    std::strftime(text, sizeof(text), "Lamborghini %Y-%m-%d %H.%M.%S", &parts);
    std::string name = std::string(text) + ".png";
    std::error_code error;
    for (int number = 2; std::filesystem::exists(folder / name, error); ++number) name = std::string(text) + " (" + std::to_string(number) + ").png";
    return name;
}

void take() { asked = true; }
bool wanted() { return asked.load(std::memory_order_relaxed); }
std::string news() {
    std::lock_guard lock(mutex);
    return std::exchange(result, {});
}

void deliver(std::vector<std::uint8_t> rgba, int width, int height) {
    asked = false;
    if (width < 1 || height < 1 || rgba.size() != std::size_t(width) * std::size_t(height) * 4) return tell("The picture could not be taken.");
    finish();
    writing = std::async(std::launch::async, [rgba = std::move(rgba), width, height]() mutable {
        // The console's picture can end a line before the window does, which leaves that line black.
        const auto last = rgba.end() - std::ptrdiff_t(width) * 4;
        for (std::size_t i = 3; i < rgba.size(); i += 4) rgba[i] = 0;
        if (height > 1 && std::all_of(last, rgba.end(), [](std::uint8_t value) { return value == 0; })) std::copy(last - std::ptrdiff_t(width) * 4, last, last);
        for (std::size_t i = 3; i < rgba.size(); i += 4) rgba[i] = 255;
        std::error_code error;
        std::filesystem::create_directories(folder(), error);
        const std::string name = file_name(folder(), std::int64_t(std::time(nullptr)));
        std::ofstream file(folder() / name, std::ios::binary);
        const auto write = [](void* to, void* data, int size) { static_cast<std::ofstream*>(to)->write(static_cast<const char*>(data), size); };
        const bool whole = file && stbi_write_png_to_func(write, &file, width, height, 4, rgba.data(), width * 4);
        file.close();
        if (!whole || !file) {
            LAMBO_LOG_WARN("photo", "%s could not be written\n", name.c_str());
            std::filesystem::remove(folder() / name, error);
            return tell("The picture could not be saved. Is the disk full?");
        }
        LAMBO_LOG_INFO("photo", "saved %s, %d x %d\n", name.c_str(), width, height);
        tell("Saved " + name);
    });
}
void finish() { if (writing.valid()) writing.get(); }

void set_blur(Blur blur) { strength = blur.strength; focus = blur.focus; }
Blur blur() { return {strength.load(), focus.load()}; }

} // namespace lambo::photo
