#pragma once

#include <optional>

// The player's own camera: the right stick turns it, and one button steps
// through the views. The main thread publishes input and settings. The game
// thread moves the camera once an update and answers guest/race_camera.c.
// docs/race-camera-source.md has the contract.
namespace lambo::camera {

inline constexpr int kPlayers = 4;
// The game has four views, 0 to 3. The wide view is the port's: view 2, further out.
inline constexpr int kCockpitView = 0;
inline constexpr int kGameViews = 4;
inline constexpr int kWideBase = 2;
inline constexpr float kWideZoom = 0.6f;
// The hood and bumper views are the port's too: view 0 from another place on the car.
// Values of enum camera_mount in guest/camera_orbit.h.
inline constexpr int kDriverMount = 0, kHoodMount = 1, kBumperMount = 2;
inline constexpr float kMinSensitivity = 0.25f;
inline constexpr float kMaxSensitivity = 2.0f;
inline constexpr float kMaxDeadzone = 0.6f;

struct Settings {
    bool stick{true};         // the right stick turns the camera
    bool view_button{true};   // Select, or V on a keyboard, changes the view
    bool invert_x{};
    bool invert_y{};
    bool recentre{true};      // go back behind the car when the stick is let go
    float sensitivity{1.0f};
    // Share of the stick's travel that counts as let go, on top of the frontend's
    // small deadzone for every stick. A resting thumb would otherwise tilt the
    // camera slowly and hold back its return.
    float deadzone{0.25f};
};

struct Stick {
    float x{}; // right positive
    float y{}; // down positive, as SDL reports it
};

struct View {
    int game_view{};
    bool wide{};
    int mount{kDriverMount}; // only with the cockpit view
    bool operator==(const View&) const = default;
};

// The view after `current`. Three or four players only have views 0 and 2, like
// the game's own view buttons. `extra` adds the hood and bumper views at the end.
View next_view(View current, int players, bool extra = false);

// The capture aids in docs/configuration.md. Nothing unless the whole text is valid.
struct Angles {
    float yaw{};
    float pitch{};
};
std::optional<Angles> parse_orbit(const char* text);
// Developer aid, game thread: fixes the angles like LAMBO_CAMERA_ORBIT.
void fix_orbit(const char* text);
std::optional<View> parse_view(const char* text);

// Degrees from the view's own direction. One step is one game update, 1/30 s.
class Orbit {
public:
    void step(Stick stick, const Settings& settings, bool cockpit);
    void recentre() { returning_ = true; }
    void reset() { *this = {}; }
    float yaw() const { return yaw_; }
    float pitch() const { return pitch_; }
private:
    float yaw_{};
    float pitch_{};
    int idle_{};
    bool returning_{};
};

// Main thread.
void publish_settings(const Settings& settings);
Settings settings();
void publish_stick(int player, Stick stick);
void request_view(int player);
// Whether the right stick turns this player's camera right now.
bool stick_active(int player);
// Whether the view button belongs to this player's race right now. True in the
// pit view too, where a press does nothing, so that it does not open the menu.
bool view_active(int player);

} // namespace lambo::camera
