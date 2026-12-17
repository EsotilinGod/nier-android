#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <limits>
#if defined(__aarch64__)
#include <arm_neon.h>
#endif

namespace nx::nvn::tuning {
struct Range { uint32_t lo = UINT32_MAX, hi = 0; };

// The largest value is the restart marker. It cannot lower the minimum.
// Mask it out for the maximum, and return UINT32_MAX for an empty range.
template<class T>
inline Range scan(const uint8_t* data, uint32_t count) {
    constexpr T stop = std::numeric_limits<T>::max();
    T lo = stop, hi = 0;
#if defined(__aarch64__)
    constexpr uint32_t lanes = 16 / sizeof(T);
    if (count >= lanes) {
        if constexpr (sizeof(T) == 1) {
            const auto restart = vdupq_n_u8(stop);
            auto a = restart, b = vdupq_n_u8(0);
            do {
                const auto x = vld1q_u8(data);
                a = vminq_u8(a, x);
                b = vmaxq_u8(b, vbicq_u8(x, vceqq_u8(x, restart)));
                data += 16;
                count -= lanes;
            } while (count >= lanes);
            lo = vminvq_u8(a);
            hi = vmaxvq_u8(b);
        }
        else if constexpr (sizeof(T) == 2) {
            const auto restart = vdupq_n_u16(stop);
            auto a = restart, b = vdupq_n_u16(0);
            do {
                const auto x = vreinterpretq_u16_u8(vld1q_u8(data));
                a = vminq_u16(a, x);
                b = vmaxq_u16(b, vbicq_u16(x, vceqq_u16(x, restart)));
                data += 16;
                count -= lanes;
            } while (count >= lanes);
            lo = vminvq_u16(a);
            hi = vmaxvq_u16(b);
        }
        else if constexpr (sizeof(T) == 4) {
            const auto restart = vdupq_n_u32(stop);
            auto a = restart, b = vdupq_n_u32(0);
            do {
                const auto x = vreinterpretq_u32_u8(vld1q_u8(data));
                a = vminq_u32(a, x);
                b = vmaxq_u32(b, vbicq_u32(x, vceqq_u32(x, restart)));
                data += 16;
                count -= lanes;
            } while (count >= lanes);
            lo = vminvq_u32(a);
            hi = vmaxvq_u32(b);
        }
    }
#endif
    for (; count; --count, data += sizeof(T)) {
        T x;
        std::memcpy(&x, data, sizeof(T));
        lo = std::min(lo, x);
        if (x != stop) hi = std::max(hi, x);
    }
    return {lo == stop ? UINT32_MAX : uint32_t(lo), uint32_t(hi)};
}

inline Range index_range(const uint8_t* data, uint32_t count, uint32_t width) {
    if (width == 2) return scan<uint16_t>(data, count);
    if (width == 4) return scan<uint32_t>(data, count);
    return scan<uint8_t>(data, count);
}

// Never recycle memory still referenced by a draw. Beyond the soft budget,
// use smaller allocations for the tail instead of another 16 MiB minimum.
constexpr uint64_t MiB = 1ull << 20;
inline uint64_t spill_size(uint64_t requested, uint64_t reserved) {
    const uint64_t floor = reserved >= 48 * MiB ? 4 * MiB : 16 * MiB;
    return std::max(floor, (requested + MiB - 1) & ~(MiB - 1));
}

inline bool submit_chunk(uint64_t draws, uint64_t limit, bool open, bool allow_cut) {
    return limit && draws >= limit && (!open || (allow_cut && draws >= 2 * limit));
}
}  // namespace nx::nvn::tuning
