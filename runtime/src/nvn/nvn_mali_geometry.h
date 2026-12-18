#pragma once
#include "nvn_mali_tuning.h"
#include "nvn_reuse.h"
#include <cstdlib>

namespace nx::nvn::geometry {
inline bool enabled() {
    static const bool on = [] {
        const char* v = std::getenv("NX_MALI_GEOMETRY");
        return v && v[0] == '1' && !std::getenv("NX_NO_DEDUP");
    }();
    return on;
}

// Same lifetime and serialization as the replay upload map. Invalidate
// before erasing any map node, including ring resets and inline writes.
inline uint64_t epoch = 1;
inline void invalidate() { ++epoch; }

struct Scan {
    uint64_t stamp = 0;
    const uint8_t* data = nullptr;
    uint32_t count = 0, width = 0;
    tuning::Range bounds;
};
inline Scan scans[1024];
inline uint64_t saved_scans = 0, saved_bytes = 0;
inline tuning::Range bounds(const uint8_t* data, uint32_t count, uint32_t width) {
    auto& e = scans[((uintptr_t(data) >> 4) ^ (uintptr_t(data) >> 16) ^ count) & 1023];
    if (e.stamp == epoch && e.data == data && e.count == count && e.width == width) {
        ++saved_scans;
        saved_bytes += uint64_t(count) * width;
        return e.bounds;
    }
    e = {epoch, data, count, width, tuning::index_range(data, count, width)};
    return e.bounds;
}

// An acceleration structure only. A bucket collision or a large uncovered
// tail falls through to the normal ordered map. Never bind guest pointers.
template<class Entry>
struct Pages {
    struct Hint {
        uint64_t stamp = 0;
        uintptr_t base = 0;
        const Entry* entry = nullptr;
    };
    Hint hints[2048]{};
    static size_t key(uintptr_t page) { return (page ^ (page >> 11)) & 2047; }
    void add(uintptr_t base, const Entry& e) {
        if ((e.size) < 4096 || e.size - 1 > UINTPTR_MAX - base) return;
        uintptr_t first = base >> 16, last = (base + e.size - 1) >> 16;
        for (uintptr_t page = first; page <= last && page - first < 64; ++page) {
            auto& h = hints[key(page)];
            if (h.stamp != epoch || h.entry->size <= e.size) h = {epoch, base, &e};
        }
    }
    template<class Upload>
    bool find(uintptr_t address, uint64_t size, uint64_t align, uint64_t prefix, Upload& out) const {
        const auto& h = hints[key(address >> 16)];
        if (h.stamp != epoch || address < h.base) return false;
        const auto& e = *h.entry;
        const uint64_t delta = address - h.base;
        if (!e.upload.ptr || !reuse::covers(delta, e.size, size, e.upload.offset, prefix, align)) return false;
        out = e.upload;
        out.ptr += delta;
        out.offset += delta;
        return true;
    }
};
}  // namespace nx::nvn::geometry
