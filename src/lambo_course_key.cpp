#include "lambo_course.h"

namespace lambo::course {

// Parts of text(). They are stored in records.json, championships.json and ghosts, so they stay.
constexpr const char* kCircuit = "circuit-";
constexpr const char* kImported = "wdc-";

std::string track_of(int circuit, const std::string& imported_title) {
    return imported_title.empty() ? kCircuit + std::to_string(circuit + 1) : kImported + imported_title;
}

std::string text(const Key& key) {
    std::string out = key.track;
    if (key.reversed) out += "/reverse";
    if (key.mirrored) out += "/mirror";
    if (key.physics_rate != 30) out += "/" + std::to_string(key.physics_rate) + "hz";
    if (key.tick_rate != 30) out += "/" + std::to_string(key.tick_rate) + "ticks";
    return out;
}

std::string title(const Key& key) {
    std::string out = key.track.starts_with(kImported) ? key.track.substr(4) : "Circuit " + key.track.substr(8);
    if (key.reversed) out += ", reverse";
    if (key.mirrored) out += ", mirrored";
    return out;
}

bool track_exists(const std::string& track) {
    const std::string circuit = kCircuit;
    if (track.starts_with(kImported)) return track.size() > std::string(kImported).size();
    return track.size() == circuit.size() + 1 && track.starts_with(circuit) && track.back() >= '1' && track.back() <= '6';
}

bool has_own_slot(const Key& key) {
    return key.track.starts_with(kCircuit) && !key.mirrored && key.physics_rate == 30 && key.tick_rate == 30;
}

} // namespace lambo::course
