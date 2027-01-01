#pragma once
// Recognizes a Steam Deck, for the settings of the first start. docs/steam-deck.md.
#include <cstdlib>
#include <fstream>
#include <string>
#include <string_view>

namespace lambo::handheld {

inline constexpr int kWidth = 1280, kHeight = 800; // the Deck's screen

// `choice` is LAMBO_HANDHELD: 1 or 0 decides. `steam` is SteamDeck, which Steam sets to 1
// for the games it starts there. The rest is the name that the firmware gives the
// computer: Jupiter is the LCD model and Galileo the OLED model.
inline bool detect(const char* choice, const char* steam, std::string_view vendor, std::string_view product) {
    if (choice && *choice) return choice[0] == '1';
    if (steam && std::string_view(steam) == "1") return true;
    return vendor == "Valve" && (product == "Jupiter" || product == "Galileo");
}

inline bool detected() {
#if defined(__linux__) && !defined(__ANDROID__)
    const auto line = [](const char* path) {
        std::string text;
        std::ifstream file(path);
        std::getline(file, text);
        return text;
    };
    return detect(std::getenv("LAMBO_HANDHELD"), std::getenv("SteamDeck"),
                  line("/sys/class/dmi/id/sys_vendor"), line("/sys/class/dmi/id/product_name"));
#else
    return detect(std::getenv("LAMBO_HANDHELD"), std::getenv("SteamDeck"), {}, {});
#endif
}

} // namespace lambo::handheld
