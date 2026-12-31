#include "lambo_quick_restart.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <vector>

#include "lambo_config.h"
#include "lambo_guest_calls.h"
#include "lambo_log.h"
#include "lambo_race_snapshot.h"
#include "lambo_vehicle.h"
#include "recomp.h"

namespace lambo::restart {
namespace {
constexpr std::uint32_t kPhase = 0x800CE6B0u, kMode = 0x800CE6B4u, kPauseMenu = 0x800CE808u;

std::atomic<bool> requested{false};

int half(std::uint8_t* rdram, std::uint32_t address) { return MEM_H(0, static_cast<gpr>(static_cast<std::int32_t>(address))); }
bool enabled() { return lambo::config::choice(lambo::config::Choice::QuickRestart) == 1; }

// Test runs: after how many updates of each race to ask, as in "60,200".
std::vector<int> planned() {
    std::vector<int> result;
    const char* text = std::getenv("LAMBO_QUICK_RESTART_AT");
    while (text && *text) {
        char* end = nullptr;
        const long updates = std::strtol(text, &end, 10);
        if (end == text) break;
        result.push_back(int(std::clamp(updates, 1l, 100000l)));
        text = *end == ',' ? end + 1 : end;
    }
    return result;
}

struct Watch {
    int race = -1, updates = 0, restarts = 0;
    bool waiting = false, ended = false;
    std::chrono::steady_clock::time_point asked{};
    lambo::race::Snapshot grid; // of the first race
};
Watch watch;

int objects_in_use(std::uint8_t* rdram) {
    int count = 0;
    for (int i = 0; i < LAMBO_VEHICLE_CAPACITY; ++i) count += half(rdram, LAMBO_VEHICLE_BASE + std::uint32_t(i) * std::uint32_t(sizeof(LamboVehicleRecord))) != 0;
    return count;
}
} // namespace

void request() { requested.store(true); }
void drop() { requested.store(false); }

bool tick(std::uint8_t* rdram) {
    if (!requested.exchange(false) || !enabled()) return false;
    const int mode = half(rdram, kMode), phase = half(rdram, kPhase);
    // The view screen of the pause menu has its own way back. An arcade round that is won has
    // paid out its time, so running it again would pay twice.
    if (half(rdram, LAMBO_GUEST_GAME_STATE_ADDR) != 8 || mode == lambo::race::Demo || phase < lambo::race::Countdown ||
        half(rdram, kPauseMenu) > 1 || (mode == lambo::race::Arcade && phase == lambo::race::Finished)) return false;
    watch.asked = std::chrono::steady_clock::now();
    watch.waiting = true;
    return true;
}

void observe(std::uint8_t* rdram) {
    const lambo::race::Snapshot race = lambo::race::latest();
    if (!race.valid) return;
    static const std::vector<int> plan = planned();
    if (race.race != watch.race) {
        watch.race = race.race;
        watch.updates = 0;
        watch.ended = false;
        if (!watch.waiting) {
            watch.grid = race;
            watch.restarts = 0;
        } else {
            watch.waiting = false;
            ++watch.restarts;
            float speed = 0, moved = 0;
            int laps = 0;
            for (std::size_t i = 0; i < race.cars.size() && i < watch.grid.cars.size(); ++i) {
                const auto &now = race.cars[i], &first = watch.grid.cars[i];
                if (now.present != first.present) moved = 1000;
                if (!now.present || !first.present) continue;
                speed = std::max(speed, std::abs(float(now.speed)));
                laps = std::max(laps, now.lap);
                moved = std::max(moved, std::hypot(now.x - first.x, now.z - first.z));
            }
            const auto& player = race.player[0];
            const auto took = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - watch.asked).count();
            LAMBO_LOG_INFO("restart", "restart=%d took_ms=%.0f phase=%d lap=%d clock=%d speed=%.0f moved=%.2f fuel=%.0f tires=%.2f objects=%d\n",
                watch.restarts, took, race.phase, laps, std::max(player.lap_ticks, 0), speed, moved, player.fuel,
                *std::min_element(player.tire.begin(), player.tire.end()), objects_in_use(rdram));
        }
    }
    if (const auto& player = race.player[0]; race.phase == lambo::race::Finished && !watch.ended && player.car >= 0) {
        watch.ended = true;
        const auto& car = race.cars[std::size_t(player.car)];
        LAMBO_LOG_INFO("restart", "ended after restarts=%d place=%d status=%d laps=%d last=%d race=%d\n",
            watch.restarts, car.place, car.status, race.laps, player.last_ticks, player.race_ticks);
    }
    if (++watch.updates; std::size_t(watch.restarts) < plan.size() && watch.updates == plan[std::size_t(watch.restarts)]) request();
}

} // namespace lambo::restart

// Does the player want RESTART and RACE AGAIN?
extern "C" void lambo_quick_restart(uint8_t*, recomp_context* ctx) {
    ctx->r2 = lambo::config::choice(lambo::config::Choice::QuickRestart) == 1;
}
