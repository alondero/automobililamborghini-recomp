// On-device check for the present stall report. One thread holds a
// priority-inheritance mutex, as Qualcomm gralloc's lock is, and another blocks
// on it. Frames then stop, and the real monitor must name the holder.
// With "undumpable", the probe starts as a release app does: zygote's switch from
// root to the app's user leaves the process non-dumpable.
// "held-probe" checks a probe that waits on the held lock instead, and
// "allocator" asks this device's gralloc as the game does around renderer setup.
#include "lambo_stall_report.h"

#include <pthread.h>
#include <sys/prctl.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <string>
#include <string_view>
#include <thread>

namespace {

std::string read_first_line(const std::string& path) {
    std::ifstream in(path);
    std::string line;
    std::getline(in, line);
    return line;
}

bool wait_until_waiter_blocked(int tid, std::chrono::milliseconds timeout) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    const std::string stat_path = "/proc/self/task/" + std::to_string(tid) + "/stat";
    const std::string wchan_path = "/proc/self/task/" + std::to_string(tid) + "/wchan";
    while (std::chrono::steady_clock::now() < deadline) {
        const auto stat = lambo::stall::parse_stat(read_first_line(stat_path));
        if (stat && stat->state == 'S') {
            const std::string wchan = read_first_line(wchan_path);
            // Non-dumpable processes may hide wchan as empty or "0". A priority-inheritance
            // futex waits in the kernel's rt_mutex code, which some kernels name instead.
            if (wchan.empty() || wchan == "0" || wchan.find("futex") != std::string::npos
                || wchan.find("rt_mutex") != std::string::npos) {
                return true;
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return false;
}

} // namespace

int main(int argc, char** argv) {
    const std::string_view mode = argc > 1 ? argv[1] : "";
    if (mode == "undumpable" || mode == "held-probe") prctl(PR_SET_DUMPABLE, 0);

    pthread_mutexattr_t attributes;
    pthread_mutexattr_init(&attributes);
    pthread_mutexattr_setprotocol(&attributes, PTHREAD_PRIO_INHERIT);
    static pthread_mutex_t lock;
    pthread_mutex_init(&lock, &attributes);

    if (mode == "allocator") {
        lambo::stall::check_buffer_allocator("on device");
        return 0;
    }
    if (mode == "held-probe") {
        std::thread holder([] {
            pthread_setname_np(pthread_self(), "PI Holder");
            pthread_mutex_lock(&lock);
            std::printf("holder tid %d\n", gettid());
            std::fflush(stdout);
            std::this_thread::sleep_for(std::chrono::seconds(2));
            pthread_mutex_unlock(&lock);
        });
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        const bool answered = lambo::stall::check_wait("Held lock check", [] {
            pthread_mutex_lock(&lock);
            pthread_mutex_unlock(&lock);
        }, std::chrono::milliseconds(500));
        holder.join();
        std::printf("answered %d dumpable after check %d\n", answered, prctl(PR_GET_DUMPABLE));
        return 0;
    }

    std::atomic<bool> holder_locked{false};
    std::atomic<int> waiter_tid{0};
    std::thread holder([&] {
        pthread_setname_np(pthread_self(), "PI Holder");
        pthread_mutex_lock(&lock);
        std::printf("holder tid %d\n", gettid());
        std::fflush(stdout);
        holder_locked.store(true, std::memory_order_release);
        std::this_thread::sleep_for(std::chrono::seconds(6));
        pthread_mutex_unlock(&lock);
    });
    const auto holder_deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (!holder_locked.load(std::memory_order_acquire) && std::chrono::steady_clock::now() < holder_deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    std::thread waiter([&] {
        pthread_setname_np(pthread_self(), "PI Waiter");
        const int tid = gettid();
        std::printf("waiter tid %d\n", tid);
        std::fflush(stdout);
        waiter_tid.store(tid, std::memory_order_release);
        pthread_mutex_lock(&lock);
        pthread_mutex_unlock(&lock);
    });
    const auto tid_deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (waiter_tid.load(std::memory_order_acquire) == 0 && std::chrono::steady_clock::now() < tid_deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    const int tid = waiter_tid.load(std::memory_order_acquire);
    if (tid == 0 || !wait_until_waiter_blocked(tid, std::chrono::seconds(2))) {
        std::fprintf(stderr, "timed out waiting for PI Waiter (tid %d) to block on futex; it waits in '%s'\n", tid,
            read_first_line("/proc/self/task/" + std::to_string(tid) + "/wchan").c_str());
        std::fflush(stderr);
        _exit(1);
    }

    lambo::stall::start();
    lambo::stall::beat();

    holder.join();
    waiter.join();
    // The report has run by now (the holder slept past the threshold).
    std::printf("dumpable after report %d\n", prctl(PR_GET_DUMPABLE));
    return 0;
}
