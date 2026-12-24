// The achievements session against a scripted server: what is sent, what is
// saved, which guest bytes a condition reads, and when an unlock counts.
#include "lambo_achievement_chime.h"
#include "lambo_achievements.h"

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <mutex>
#include <thread>
#if !defined(_WIN32)
#include <sys/stat.h>
#endif

namespace ra = lambo::achievements;
namespace http = lambo::http;
namespace {

// 101 is already earned. 102 needs guest byte 0x801000 == 5 as RetroAchievements
// addresses it. 103 counts frames where 0x2000 == 1. 104 is never met.
constexpr char game_set[] = R"({"Success":true,"GameId":7,"Title":"Test Game","ImageIconUrl":"http://media/i.png",
"RichPresenceGameId":7,"RichPresencePatch":"","ConsoleId":2,"Sets":[{"AchievementSetId":70,"GameId":7,"Title":null,
"Type":"core","ImageIconUrl":"http://media/i.png","Achievements":[
{"ID":104,"Title":"Never","Description":"d","Flags":3,"Points":10,"MemAddr":"0xH003000=9","Author":"a","BadgeName":"4","Created":1,"Modified":1},
{"ID":102,"Title":"Five & <b>","Description":"Reach five","Flags":3,"Points":5,"MemAddr":"0xH001000=5","Author":"a","BadgeName":"2","Created":1,"Modified":1},
{"ID":103,"Title":"Count","Description":"d","Flags":3,"Points":1,"MemAddr":"M:0xH002000=1.4.","Author":"a","BadgeName":"3","Created":1,"Modified":1},
{"ID":101,"Title":"Done","Description":"d","Flags":3,"Points":3,"MemAddr":"0xH003000=8","Author":"a","BadgeName":"1","Created":1,"Modified":1}
],"Leaderboards":[]}]})";
constexpr char png[] = "\x89PNG\r\n\x1a\nrest";

std::mutex server_mutex;
std::vector<http::Request> sent;
bool online = true;
bool token_valid = true;

bool contains(const std::string& text, const char* part) { return text.find(part) != std::string::npos; }

http::Response serve(const http::Request& request) {
    std::lock_guard lock(server_mutex);
    sent.push_back(request);
    if (!online) return {0, "", "no route"};
    const std::string& form = request.post_data;
    if (contains(form, "r=login2")) {
        const bool good = contains(form, "p=") ? contains(form, "p=s3cret") : token_valid && contains(form, "t=TOKEN");
        if (!good) return {401, R"({"Success":false,"Error":"Invalid details","Status":401,"Code":"invalid_credentials"})", ""};
        return {200, R"({"Success":true,"User":"Racer","Token":"TOKEN","Score":1,"SoftcoreScore":2,"Messages":0})", ""};
    }
    if (contains(form, "r=achievementsets")) return {200, game_set, ""};
    if (contains(form, "r=startsession"))
        return {200, R"({"Success":true,"Unlocks":[{"ID":101,"When":1234567890}],"HardcoreUnlocks":[]})", ""};
    if (contains(form, "r=awardachievement"))
        return {200, R"({"Success":true,"Score":1,"SoftcoreScore":7,"AchievementID":102,"AchievementsRemaining":2})", ""};
    if (contains(request.url, "/Badge/")) return {200, std::string(png, sizeof(png) - 1), ""};
    return {200, R"({"Success":true})", ""};
}

void require(bool condition, const char* message) {
    if (!condition) { std::cerr << message << '\n'; std::_Exit(1); }
}

template <typename Condition>
void eventually(Condition condition, const char* message) {
    for (int i = 0; i < 500; ++i) {
        if (condition()) return;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    require(false, message);
}

size_t count_sent(const char* part) {
    std::lock_guard lock(server_mutex);
    return std::count_if(sent.begin(), sent.end(), [&](const auto& r) { return contains(r.post_data, part); });
}

std::string read(const std::filesystem::path& path) {
    std::ifstream file(path);
    return {std::istreambuf_iterator<char>(file), {}};
}

const ra::Achievement& row(const ra::Snapshot& snapshot, uint32_t id) {
    const auto it = std::find_if(snapshot.achievements.begin(), snapshot.achievements.end(),
        [&](const auto& a) { return a.id == id; });
    require(it != snapshot.achievements.end(), "an achievement is missing from the list");
    return *it;
}

bool chime_is_playing() {
    std::vector<int16_t> samples(200);
    ra::chime::mix(samples.data(), samples.size() / 2, 32000);
    return std::any_of(samples.begin(), samples.end(), [](int16_t s) { return s != 0; });
}
} // namespace

int main(int argc, char** argv) {
    require(argc == 2, "usage: lambo_achievements_tests <empty folder>");
#if !defined(_WIN32)
    umask(0);  // The token file must be private without help from the umask.
#endif
    const std::filesystem::path profile = argv[1];
    std::filesystem::remove_all(profile);
    const auto session_file = profile / "retroachievements.json";
    std::vector<uint8_t> rdram(0x800000);
    const auto frames = [&](int count) { for (int i = 0; i < count; ++i) ra::vi_frame(rdram.data(), true); };

    require(ra::snapshot().status == ra::Status::Unavailable, "nothing runs before initialize");
    ra::vi_frame(rdram.data(), true);
    ra::initialize({session_file, "TestPort/1.0 (Linux)", "http://localhost:1", serve});
    require(ra::snapshot().status == ra::Status::SignedOut, "a new profile starts signed out");

    ra::sign_in("racer", "wrong");
    eventually([] { return ra::snapshot().status == ra::Status::SignedOut && ra::snapshot().message == "Invalid details"; },
               "a rejected password shows the server's reason");
    require(!std::filesystem::exists(session_file), "a rejected sign-in is not saved");

    ra::sign_in("racer", "s3cret");
    eventually([] { return ra::snapshot().status == ra::Status::Ready; }, "sign-in loads the set");
    const auto saved = read(session_file);
    require(contains(saved, "TOKEN") && !contains(saved, "s3cret"), "the token is saved and the password is not");
#if !defined(_WIN32)
    require((std::filesystem::status(session_file).permissions() & std::filesystem::perms(077)) == std::filesystem::perms::none,
            "only the owner can read the token");
#endif
    require(count_sent("ec39579f066a9714ff030d07dec3c9d3") >= 1, "the game is identified by the ROM's MD5");
    {
        std::lock_guard lock(server_mutex);
        for (const auto& request : sent) {
            require(request.user_agent.starts_with("TestPort/1.0 (Linux) rcheevos/"), "every request names the port");
            require(!contains(request.post_data, "h=1"), "nothing is sent in hardcore mode");
        }
    }

    auto view = ra::snapshot();
    require(view.user == "Racer" && view.game == "Test Game" && view.achievements.size() == 4, "the list is loaded");
    require(view.achievements.front().id == 101 && row(view, 101).unlocked && !row(view, 102).unlocked,
            "earlier unlocks are synced and listed first");
    require(row(view, 101).badge_url != row(view, 102).badge_url && contains(row(view, 102).badge_url, "_lock"),
            "a locked badge is grey");
    auto toast = ra::take_toast();
    require(toast && contains(toast->title, "Racer") && contains(toast->detail, "1 of 4"), "sign-in is announced");
    require(!ra::take_toast(), "it is announced once");

    const std::string badge_url = row(view, 101).badge_url;
    eventually([&] { return ra::badge(badge_url).has_value(); }, "a badge is downloaded");
    require(ra::badge(badge_url)->size() == sizeof(png) - 1, "the badge is the PNG");

    // The host byte at an offset is read as it is. The guest calls it 0x1003.
    frames(5);
    ra::set_paused("a cheat is on");
    frames(2);
    rdram[0x1000] = 5;
    frames(5);
    require(ra::snapshot().paused == "a cheat is on" && !row(ra::snapshot(), 102).unlocked, "nothing is earned while paused");
    ra::set_paused(nullptr);
    frames(5);
    require(ra::snapshot().paused.empty() && !row(ra::snapshot(), 102).unlocked,
            "a condition already met when the pause ends does not count");
    rdram[0x1000] = 0;
    frames(2);
    rdram[0x1000] = 5;
    frames(2);
    view = ra::snapshot();
    require(row(view, 102).unlocked && view.achievements[2].id == 102, "an unlock keeps its place in the list");
    require(ra::earned_toast_waiting(), "an unlock does not wait behind a notice");
    toast = ra::take_toast();
    require(toast && toast->earned && toast->heading == "Achievement unlocked" && toast->title == "Five & <b>" &&
            !contains(toast->badge_url, "_lock"), "an unlock shows its card");
    require(ra::flush(std::chrono::seconds(5)), "the unlock is sent before exit");
    require(count_sent("r=awardachievement") == 1 && count_sent("a=102") == 1 && count_sent("h=0") >= 1,
            "one casual unlock is sent");

    rdram[0x2000] = 1;
    frames(130);
    require(row(ra::snapshot(), 103).unlocked, "a counted achievement is earned");
    ra::take_toast();

    ra::sign_out();
    require(ra::snapshot().status == ra::Status::SignedOut && ra::snapshot().achievements.empty() &&
            !std::filesystem::exists(session_file), "signing out forgets the player");

    // An account that cannot be reached is kept. One that is refused is forgotten.
    ra::sign_in("racer", "s3cret");
    eventually([] { return ra::snapshot().status == ra::Status::Ready; }, "the player can sign in again");
    { std::lock_guard lock(server_mutex); online = false; }
    ra::retry();
    eventually([] { return ra::snapshot().status == ra::Status::Offline; }, "a lost connection is reported");
    require(std::filesystem::exists(session_file), "being offline keeps the sign-in");
    { std::lock_guard lock(server_mutex); online = true; token_valid = false; }
    ra::retry();
    eventually([] { return ra::snapshot().status == ra::Status::SignedOut; }, "a refused token asks for the password");
    require(!std::filesystem::exists(session_file), "a refused token is deleted");

    // The sound starts, ends, and a loud frame saturates instead of wrapping.
    std::vector<int16_t> loud(32000 * 2 * 3, 32767);
    require(!chime_is_playing(), "there is no sound until something is earned");
    ra::chime::play();
    require(chime_is_playing(), "the sound plays");
    ra::chime::play();
    ra::chime::mix(loud.data(), loud.size() / 2, 32000);
    require(*std::min_element(loud.begin(), loud.end()) > 0, "mixing saturates");
    require(!chime_is_playing(), "the sound ends");
    std::cout << "achievements ok" << std::endl;
    // The worker threads are detached and still use the transport.
    std::_Exit(0);
}
