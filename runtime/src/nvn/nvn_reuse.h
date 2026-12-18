#pragma once
#include <algorithm>
#include <cstdint>
#include <cstddef>
#include <cstring>

namespace nx::nvn::reuse {
// A trimmed vertex binding subtracts prefix from the final byte offset.
// Never borrow padding, unaligned bytes or a range crossing the original copy.
inline bool covers(uint64_t delta, uint64_t length, uint64_t requested,
                   uint64_t offset, uint64_t prefix, uint64_t alignment) {
    if (delta > length || requested > length - delta || delta > UINT64_MAX - offset) return false;
    return offset + delta >= prefix && alignment && (offset + delta) % alignment == 0;
}

// Distances, not pointer subtraction across unrelated guest allocations.
inline bool outside(uintptr_t start, uintptr_t query, uint64_t longest) {
    return start <= query && query - start >= longest;
}

// Prefix is a multiple of 256 for trimmed vertices. The GPU binding is
// relative to the original vertex zero, even if the draw touches only a tail.
inline uint64_t ring_start(uint64_t aligned, uint64_t size, uint64_t ring, uint64_t prefix) {
    uint64_t off = aligned % ring;
    uint64_t lap = aligned - off;
    if (off + size > ring) return lap + ring + prefix;
    return lap + std::max(off, prefix);
}

template<class Emit>
inline void adjacent(uint32_t mask, Emit emit) {
    mask &= 0xffffu;
    uint32_t first = 0;
    while (mask) {
        while (!(mask & (1u << first))) ++first;
        uint32_t end = first;
        do { mask &= ~(1u << end); ++end; } while (end < 16 && (mask & (1u << end)));
        emit(first, end - first);
        first = end;
    }
}

// 256 slots, lazily allocated by the caller. Full keys are compared on
// every hit. Only indices are kept here so a growing vector stays valid.
struct ConstantsIndex {
    uint16_t heads[256]{}, next[256]{};
    void clear() { std::memset(heads, 0, sizeof heads); }
    static unsigned bucket(int stage, const void* storage, std::size_t bytes) {
        const auto* src = static_cast<const uint8_t*>(storage);
        uint64_t h = uint64_t(stage);
        for (std::size_t i = 0; i < bytes; i += 8) {
            uint64_t word = 0;
            std::memcpy(&word, src + i, std::min<std::size_t>(8, bytes - i));
            h = (h ^ word) * 0x9e3779b97f4a7c15ULL;
            h ^= h >> 31;
        }
        return unsigned(h >> 56);
    }
    void add(unsigned bucket, unsigned index) {
        next[index] = heads[bucket];
        heads[bucket] = uint16_t(index + 1);
    }
};
}  // namespace nx::nvn::reuse
