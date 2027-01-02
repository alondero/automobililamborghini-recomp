#pragma once
// Writes one file at a time on a thread of its own. Any thread may start a file or wait for
// it. The process ends without running destructors, so main.cpp waits before it does.
#include <future>
#include <mutex>
#include <utility>

namespace lambo {

class FileWriter {
public:
    template<class Write> void start(Write write) {
        std::lock_guard lock(mutex_);
        wait();
        writing_ = std::async(std::launch::async, std::move(write));
    }
    void finish() {
        std::lock_guard lock(mutex_);
        wait();
    }
private:
    void wait() { if (writing_.valid()) writing_.get(); }
    std::mutex mutex_;
    std::future<void> writing_;
};

} // namespace lambo
