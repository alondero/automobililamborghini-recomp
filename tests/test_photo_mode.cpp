// The files of the photo mode: their names, their pixels and what a failure says.
#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>

#include "lambo_file_writer.h"
#include "lambo_photo_mode.h"
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#include "stb/stb_image.h"

using namespace lambo;
namespace {
std::filesystem::path data;
int failures = 0;
void check(bool condition, const char* message) {
    if (condition) return;
    ++failures;
    std::fprintf(stderr, "FAIL %s\n", message);
}
} // namespace
namespace lambo::config { std::filesystem::path app_config_dir() { return data; } }

int main() {
    data = std::filesystem::temp_directory_path() / "lambo-photo-test";
    std::filesystem::remove_all(data);
    std::filesystem::create_directories(data);

    const std::string first = photo::file_name(data, 1700000000);
    check(first.starts_with("Lamborghini 2023-11-1") && first.ends_with(".png") && first.find(':') == std::string::npos, "a name that every system takes");
    std::ofstream(data / first) << "x";
    check(photo::file_name(data, 1700000000).ends_with(" (2).png"), "two pictures in one second keep both");

    photo::take();
    check(photo::wanted() && photo::news().empty(), "waits for the renderer");
    std::vector<std::uint8_t> pixels{10, 20, 30, 0, 40, 50, 60, 0, 70, 80, 90, 0, 1, 2, 3, 0, 4, 5, 6, 0, 7, 8, 9, 0};
    photo::deliver(pixels, 3, 2);
    photo::finish();
    check(!photo::wanted(), "one wish is one picture");
    const std::string news = photo::news();
    check(news.starts_with("Saved Lamborghini ") && photo::news().empty(), "the news come once");
    int w = 0, h = 0, channels = 0;
    unsigned char* read = stbi_load((photo::folder() / news.substr(6)).string().c_str(), &w, &h, &channels, 4);
    check(read && w == 3 && h == 2, "a whole picture");
    for (int i = 0; read && i < 24; ++i) check(read[i] == (i % 4 == 3 ? 255 : pixels[std::size_t(i)]), "the same colours, and solid");
    stbi_image_free(read);

    // The video picture can end a line before the window does.
    std::vector<std::uint8_t> edged(pixels);
    edged.insert(edged.end(), 12, 0);
    photo::deliver(edged, 3, 3);
    photo::finish();
    read = stbi_load((photo::folder() / photo::news().substr(6)).string().c_str(), &w, &h, &channels, 4);
    check(read && h == 3 && read[24] == 1 && read[34] == 9, "no black line at the bottom");
    stbi_image_free(read);

    photo::take();
    photo::deliver({}, 0, 0);
    check(!photo::wanted() && photo::news() == "The picture could not be taken.", "a renderer that cannot says so");
    std::filesystem::remove_all(photo::folder());
    std::ofstream(photo::folder()) << "a file where the folder should be";
    photo::deliver(pixels, 3, 2);
    photo::finish();
    check(photo::news().starts_with("The picture could not be saved"), "a full or closed disk says so");

    // The ghosts page, the game and the end of the program can wait for one file together.
    FileWriter writer;
    std::atomic<int> written{0}, early{0};
    for (int i = 0; i < 20; ++i) {
        writer.start([&] { std::this_thread::sleep_for(std::chrono::milliseconds(2)); ++written; });
        std::array<std::thread, 4> waiting;
        for (std::thread& thread : waiting) thread = std::thread([&, i] { writer.finish(); early += written <= i; });
        for (std::thread& thread : waiting) thread.join();
    }
    check(written == 20 && early == 0, "everyone who waits sees the whole file");

    photo::set_blur({0.5f, 12});
    check(photo::blur().strength == 0.5f && photo::blur().focus == 12, "the blur for the renderer");
    std::filesystem::remove_all(data);
    std::puts(failures ? "photo mode: failed" : "photo mode: all checks passed");
    return failures != 0;
}
