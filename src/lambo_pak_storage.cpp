#include "lambo_pak_storage.h"
#include "lambo_log.h"

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>

namespace {

constexpr auto kSaveDebounce = std::chrono::milliseconds(250);
constexpr unsigned kChannelCount = 4;

struct StorageState {
    std::mutex mutex;
    std::condition_variable changed;
    std::thread worker;
    std::string path{"lambo_controller_pak.mpk"};
    std::string legacy_path;
    // The game-thread image. Writes go through the channel-aware block API
    // under image_mutex; the worker copies it once at the debounce deadline
    // instead of copying 32 KiB on every 32-byte Joybus block write.
    std::mutex image_mutex;
    const uint8_t* live_image = nullptr;
    // Reused staging buffer: the worker is the only copier and does not start
    // another copy until the current publish has completed.
    std::array<uint8_t, LAMBO_PAK_SIZE> snapshot{};
    std::chrono::steady_clock::time_point deadline{};
    uint64_t generation = 0;
    uint64_t copy_count = 0;
    uint64_t last_copy_us = 0;
    bool dirty = false;
    // The last write failed, so snapshot holds a save that is not on disk. The
    // next flush sets retry to publish it again. The live image cannot be used:
    // its owner may free it once a flush or shutdown completes.
    bool unsaved = false;
    bool retry = false;
    bool writing = false;
    bool flush_requested = false;
    bool stopping = false;
    bool shutdown_in_progress = false;
    LamboPakIoResult last_result{};
#if defined(LAMBO_PAK_STORAGE_TESTING)
    LamboPakStorageWriteHook write = lambo_pak_write_file;
#endif
};

std::array<StorageState, kChannelCount>& states() {
    static std::array<StorageState, kChannelCount> value;
    return value;
}

StorageState& state(unsigned channel) {
    return states()[channel < kChannelCount ? channel : kChannelCount - 1];
}

std::atomic_bool exit_handler_registered{false};

LamboPakIoResult idle_result() {
    LamboPakIoResult result{};
    result.ok = 1;
    result.format = LAMBO_PAK_FORMAT_RAW;
    result.container_size = LAMBO_PAK_SIZE;
    return result;
}

std::string port_path(const std::string& primary_path, unsigned channel) {
    if (channel == 0) return primary_path;
    const size_t slash = primary_path.find_last_of("/\\");
    const size_t dot = primary_path.find_last_of('.');
    const bool has_extension = dot != std::string::npos &&
        (slash == std::string::npos || dot > slash);
    std::string stem = has_extension ? primary_path.substr(0, dot) : primary_path;
    const std::string extension = has_extension ? primary_path.substr(dot) : std::string();
    // configure_ports() normally names port one .p1. Strip that suffix before
    // deriving siblings; an exact legacy file selected by configure() has no
    // such suffix and is left intact.
    if (stem.size() >= 3 && stem.compare(stem.size() - 3, 3, ".p1") == 0)
        stem.resize(stem.size() - 3);
    return stem + ".p" + std::to_string(channel + 1) + extension;
}

void publish_snapshot(StorageState& storage, std::unique_lock<std::mutex>& lock,
                      const std::array<uint8_t, LAMBO_PAK_SIZE>& image,
                      const std::string& path) {
    storage.writing = true;
    lock.unlock();
    const LamboPakIoResult result =
#if defined(LAMBO_PAK_STORAGE_TESTING)
        storage.write(path.c_str(), image.data());
#else
        lambo_pak_write_file(path.c_str(), image.data());
#endif
    if (!result.ok) LAMBO_LOG_ERROR("pak", "save failed: %s\n", result.error);
    lock.lock();
    storage.last_result = result;
    storage.unsaved = !result.ok;
    storage.writing = false;
    storage.changed.notify_all();
}

void storage_worker(StorageState& storage) {
    std::unique_lock lock(storage.mutex);
    for (;;) {
        storage.changed.wait(lock, [&storage] {
            return storage.dirty || storage.retry || storage.stopping;
        });
        if (!storage.dirty && !storage.retry && storage.stopping) return;

        // A newer save, if any, replaces the failed one.
        const bool retry_failed = storage.retry && !storage.dirty;
        storage.retry = false;
        if (retry_failed) {
            const std::string path = storage.path;
            publish_snapshot(storage, lock, storage.snapshot, path);
            if (!storage.dirty) storage.flush_requested = false;
            storage.changed.notify_all();
            continue;
        }

        if (!storage.stopping && !storage.flush_requested) {
            const uint64_t generation = storage.generation;
            const auto deadline = storage.deadline;
            storage.changed.wait_until(lock, deadline, [&storage, generation] {
                return storage.stopping || storage.flush_requested ||
                       storage.generation != generation;
            });
            if (!storage.stopping && !storage.flush_requested &&
                storage.generation != generation) {
                continue;
            }
        }

        if (!storage.dirty) continue;
        if (storage.live_image == nullptr) {
            storage.dirty = false;
            continue;
        }

        // Snapshot once at the quiet end of the burst. image_mutex also guards
        // game-thread block writes, so this copy cannot tear a 32-byte block.
        const auto copy_started = std::chrono::steady_clock::now();
        {
            std::lock_guard image_lock(storage.image_mutex);
            std::memcpy(storage.snapshot.data(), storage.live_image, LAMBO_PAK_SIZE);
        }
        storage.last_copy_us = static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::microseconds>(
                std::chrono::steady_clock::now() - copy_started).count());
        storage.copy_count++;
        const std::string path = storage.path;
        storage.dirty = false;
        LAMBO_LOG_DEBUG("pak", "snapshot copy #%llu took %llu us\n",
                        (unsigned long long)storage.copy_count,
                        (unsigned long long)storage.last_copy_us);
        publish_snapshot(storage, lock, storage.snapshot, path);
        if (!storage.dirty) storage.flush_requested = false;
        storage.changed.notify_all();
        if (storage.stopping && !storage.dirty) return;
    }
}

void register_exit_handler() {
    if (!exit_handler_registered.exchange(true, std::memory_order_acq_rel))
        std::atexit(lambo_pak_storage_shutdown);
}

bool start_worker(StorageState& storage) {
    if (storage.shutdown_in_progress || storage.stopping) return false;
    if (storage.worker.joinable()) return true;
    storage.stopping = false;
    storage.worker = std::thread(storage_worker, std::ref(storage));
    register_exit_handler();
    return true;
}

LamboPakIoResult flush_one(StorageState& storage) {
    std::unique_lock lock(storage.mutex);
    if (storage.unsaved && !storage.dirty && !storage.writing) storage.retry = true;
    if (storage.dirty || storage.writing || storage.retry) {
        storage.flush_requested = true;
        storage.changed.notify_all();
        storage.changed.wait(lock, [&storage] {
            return !storage.dirty && !storage.writing && !storage.retry;
        });
    }
    return storage.last_result.ok ? storage.last_result :
           (storage.last_result.error[0] != '\0' ? storage.last_result : idle_result());
}

void shutdown_one(StorageState& storage) {
    std::unique_lock lock(storage.mutex);
    if (storage.shutdown_in_progress) {
        storage.changed.wait(lock, [&storage] { return !storage.shutdown_in_progress; });
        return;
    }
    storage.shutdown_in_progress = true;
    lock.unlock();

    (void)flush_one(storage);

    lock.lock();
    storage.stopping = true;
    storage.changed.notify_all();
    lock.unlock();

    if (storage.worker.joinable()) storage.worker.join();

    lock.lock();
    storage.stopping = false;
    storage.shutdown_in_progress = false;
    storage.flush_requested = false;
    // The worker is gone and the path may change, so the failed save ends here.
    storage.unsaved = false;
    storage.changed.notify_all();
}

} // namespace

extern "C" void lambo_pak_storage_configure_ports(const char* primary_path, const char* legacy_path) {
    if (primary_path == nullptr || primary_path[0] == '\0') return;
    lambo_pak_storage_shutdown();
    for (unsigned channel = 0; channel < kChannelCount; ++channel) {
        StorageState& storage = state(channel);
        std::lock_guard lock(storage.mutex);
        storage.path = port_path(primary_path, channel);
        storage.legacy_path = channel == 0 && legacy_path != nullptr ? legacy_path : "";
        storage.last_result = idle_result();
    }
}

extern "C" void lambo_pak_storage_configure(const char* path) {
    lambo_pak_storage_configure_ports(path, nullptr);
}

extern "C" const char* lambo_pak_storage_path(void) {
    return lambo_pak_storage_path_for_channel(0);
}

extern "C" const char* lambo_pak_storage_path_for_channel(unsigned channel) {
    return state(channel).path.c_str();
}

extern "C" LamboPakIoResult lambo_pak_storage_load_channel(unsigned channel, uint8_t image[LAMBO_PAK_SIZE]) {
    StorageState& storage = state(channel);
    std::lock_guard lock(storage.mutex);
    if (lambo_pak_file_exists(storage.path.c_str()))
        return lambo_pak_read_file(storage.path.c_str(), image);
    if (!storage.legacy_path.empty() && lambo_pak_file_exists(storage.legacy_path.c_str()))
        return lambo_pak_read_file(storage.legacy_path.c_str(), image);
    return lambo_pak_read_file(storage.path.c_str(), image);
}

extern "C" LamboPakIoResult lambo_pak_storage_load(uint8_t image[LAMBO_PAK_SIZE]) {
    return lambo_pak_storage_load_channel(0, image);
}

extern "C" void lambo_pak_storage_schedule_save_channel(unsigned channel, const uint8_t image[LAMBO_PAK_SIZE]) {
    StorageState& storage = state(channel);
    std::lock_guard lock(storage.mutex);
    if (!start_worker(storage)) {
        LAMBO_LOG_WARN("pak", "save during shutdown dropped\n");
        return;
    }
    const bool first_dirty = !storage.dirty;
    storage.live_image = image;
    storage.dirty = true;
    storage.generation++;
    storage.deadline = std::chrono::steady_clock::now() + kSaveDebounce;
    // Later blocks in a burst only extend the deadline; the worker does not
    // need a wakeup until it either reaches the quiet deadline or flushes.
    if (first_dirty) storage.changed.notify_all();
}

extern "C" void lambo_pak_storage_schedule_save(const uint8_t image[LAMBO_PAK_SIZE]) {
    lambo_pak_storage_schedule_save_channel(0, image);
}

extern "C" void lambo_pak_storage_write_block_channel(unsigned channel,
                                              uint8_t image[LAMBO_PAK_SIZE],
                                              unsigned address,
                                              const uint8_t* data,
                                              size_t size) {
    StorageState& storage = state(channel);
    std::lock_guard lock(storage.image_mutex);
    for (size_t k = 0; k < size; k++) {
        image[(address + k) & (LAMBO_PAK_SIZE - 1u)] = data[k];
    }
}

extern "C" void lambo_pak_storage_write_block(uint8_t image[LAMBO_PAK_SIZE],
                                              unsigned address,
                                              const uint8_t* data,
                                              size_t size) {
    lambo_pak_storage_write_block_channel(0, image, address, data, size);
}

extern "C" uint64_t lambo_pak_storage_copy_count(void) {
    uint64_t total = 0;
    for (unsigned channel = 0; channel < kChannelCount; ++channel) {
        StorageState& storage = state(channel);
        std::lock_guard lock(storage.mutex);
        total += storage.copy_count;
    }
    return total;
}

extern "C" LamboPakIoResult lambo_pak_storage_flush(void) {
    LamboPakIoResult first_error{};
    LamboPakIoResult port_one = idle_result();
    bool have_error = false;
    for (unsigned channel = 0; channel < kChannelCount; ++channel) {
        const LamboPakIoResult result = flush_one(state(channel));
        if (channel == 0) port_one = result;
        if (!result.ok && !have_error) {
            first_error = result;
            have_error = true;
        }
    }
    return have_error ? first_error : port_one;
}

extern "C" void lambo_pak_storage_shutdown(void) {
    for (unsigned channel = 0; channel < kChannelCount; ++channel)
        shutdown_one(state(channel));
}

#if defined(LAMBO_PAK_STORAGE_TESTING)
extern "C" void lambo_pak_storage_set_write_hook(LamboPakStorageWriteHook hook) {
    for (unsigned channel = 0; channel < kChannelCount; ++channel) {
        StorageState& storage = state(channel);
        std::lock_guard lock(storage.mutex);
        storage.write = hook != nullptr ? hook : lambo_pak_write_file;
    }
}
#endif
