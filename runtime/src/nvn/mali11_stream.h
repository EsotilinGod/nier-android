#pragma once
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <mutex>
#include <thread>
#include <condition_variable>

namespace nx::nvn::stream11 {
// One producer on the NVN replay thread. Only split large, independent
// byte copies. No command buffer or renderer state is accessed by the worker.
class CopyWorker {
    std::mutex lock;
    std::condition_variable wake, finished;
    uint8_t* dst = nullptr;
    const uint8_t* src = nullptr;
    size_t bytes = 0;
    bool stop = false;
    std::thread thread;
    void run() {
        std::unique_lock<std::mutex> guard(lock);
        for (;;) {
            wake.wait(guard, [&]{ return bytes || stop; });
            if (stop) return;
            std::memcpy(dst, src, bytes);
            bytes = 0;
            finished.notify_one();
        }
    }
public:
    CopyWorker() : thread([this] { run(); }) {}
    ~CopyWorker() {
        { std::lock_guard<std::mutex> guard(lock); stop = true; }
        wake.notify_one();
        thread.join();
    }
    void copy(uint8_t* to, const uint8_t* from, size_t n) {
        const size_t mid = (n / 2) & ~size_t(63);
        if (!mid) { std::memcpy(to, from, n); return; }
        {
            std::lock_guard<std::mutex> guard(lock);
            dst = to + mid;
            src = from + mid;
            bytes = n - mid;
        }
        wake.notify_one();
        std::memcpy(to, from, mid);
        std::unique_lock<std::mutex> guard(lock);
        finished.wait(guard, [&]{ return !bytes; });
    }
};

struct Stats {
    uint64_t extra = 0, appends = 0, saved = 0, parallel = 0, blocks = 0;
};
inline Stats stats;
inline uint64_t reserved = 0;
inline uint64_t capacity(uint64_t length) {
    constexpr uint64_t maxSize = 4ull << 20;
    constexpr uint64_t maxExtra = 8ull << 20;
    if (length < 65536 || length >= maxSize || reserved >= maxExtra) return length;
    const uint64_t extra = std::min({length, maxSize - length, maxExtra - reserved});
    return length + (extra & ~uint64_t(255));
}
inline bool enabled() {
    static const bool yes = [] {
        const char* e = std::getenv("NX_MALI_STREAM");
        return e && e[0] == '1';
    }();
    return yes;
}
inline void transfer(uint8_t* dst, const uint8_t* src, uint64_t size, bool geometry, bool block) {
    static const uint64_t threshold = []() -> uint64_t {
        const char* v = std::getenv("NX_MALI_COPY_KB");
        return !v ? 0 : !std::strcmp(v,"512") ? 524288 : !std::strcmp(v,"256") ? 262144 : 0;
    }();
    if (threshold && size >= threshold && (geometry || block)) {
        static CopyWorker helper;
        helper.copy(dst, src, size);
        stats.parallel += size;
        if (block) ++stats.blocks;
    } else std::memcpy(dst, src, size);
}
} // namespace nx::nvn::stream11
