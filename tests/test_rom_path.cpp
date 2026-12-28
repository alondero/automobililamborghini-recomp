#include "lambo_rom_path.h"

#include <chrono>
#include <cstdio>
#include <fstream>

int main() {
    const auto directory = std::filesystem::temp_directory_path() /
        ("lambo-rom-path-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    const auto executable_dir = directory / "exe";
    std::filesystem::create_directories(executable_dir);
    int failures = 0;
    auto expect = [&](const std::optional<std::filesystem::path>& path, const char* message) {
        if (lambo::find_default_rom_path(executable_dir, directory) != path) {
            std::fprintf(stderr, "FAIL: %s\n", message);
            ++failures;
        }
    };
    constexpr const char* alternate = "Automobili Lamborghini (USA).n64";
    const auto primary = directory / lambo::default_rom_filename;
    const auto beside_exe = executable_dir / lambo::default_rom_filename;
    expect(std::nullopt, "no files leaves ROM selection to the caller");
    std::ofstream(beside_exe).put('x');
    expect(beside_exe, "ROM beside the executable is found from a different directory");
    std::ofstream(directory / alternate).put('x');
    expect(directory / alternate, "the working directory takes precedence, including n64");
    std::ofstream(primary).put('x');
    expect(primary, "z64 wins when both exist, even with invalid contents");
    std::filesystem::remove(primary);
    std::filesystem::create_directory(primary);
    expect(primary, "an invalid existing default is not silently bypassed");
    std::filesystem::remove(primary);
    std::filesystem::remove(directory / alternate);
    std::filesystem::create_directory(directory / alternate);
    expect(beside_exe, "a directory is not an alternate ROM file");
    // A name this long makes the lookup fail on POSIX. Windows may report it as
    // not found instead; either way it must not hide the ROM beside the exe.
    const std::filesystem::path refused(std::string(5000, 'x'));
    if (lambo::find_default_rom_path(executable_dir, refused) != beside_exe) {
        std::fputs("FAIL: a refused working directory hides the ROM beside the executable\n", stderr);
        ++failures;
    }
    std::filesystem::remove(beside_exe);
    std::error_code refused_error;
    const bool refused_exists = std::filesystem::exists(refused / lambo::default_rom_filename, refused_error);
    const std::optional<std::filesystem::path> expected_default =
        (refused_error || refused_exists)
            ? std::optional<std::filesystem::path>(refused / lambo::default_rom_filename)
            : std::nullopt;
    if (lambo::find_default_rom_path(executable_dir, refused) != expected_default) {
        std::fputs("FAIL: the refused path is not reported when the lookup fails\n", stderr);
        ++failures;
    }
    std::filesystem::remove_all(directory);
    if (failures == 0) std::puts("ROM paths: all cases passed");
    return failures == 0 ? 0 : 1;
}
