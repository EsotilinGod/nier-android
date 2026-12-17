#include "nvn_mali_tuning.h"
#include <cassert>
#include <cstdio>
#include <random>
#include <vector>
using namespace nx::nvn::tuning;

template<class T>
void compare() {
    std::mt19937 rng(42);
    constexpr T stop = std::numeric_limits<T>::max();
    for (unsigned n = 0; n < 520; ++n) {
        for (unsigned mode = 0; mode < 4; ++mode) {
            std::vector<uint8_t> bytes(1 + n * sizeof(T));
            uint8_t* data = bytes.data() + 1;
            uint32_t lo = UINT32_MAX, hi = 0;
            for (unsigned i = 0; i < n; ++i) {
                T x = mode == 0 ? stop : mode == 1 ? 0 : mode == 2 && i % 3 ? stop : T(rng());
                std::memcpy(data + i * sizeof(T), &x, sizeof(T));
                if (x == stop) continue;
                lo = std::min(lo, uint32_t(x));
                hi = std::max(hi, uint32_t(x));
            }
            auto r = index_range(data, n, sizeof(T));
            assert(r.lo == lo && r.hi == hi);
        }
    }
}
int main() {
    compare<uint8_t>(); compare<uint16_t>(); compare<uint32_t>();
    assert(!submit_chunk(1000, 0, false, true));
    assert(!submit_chunk(299, 300, false, false));
    assert(submit_chunk(300, 300, false, false));
    assert(!submit_chunk(600, 300, true, false));
    assert(submit_chunk(300, 150, true, true));
    assert(!submit_chunk(299, 150, true, true));
    assert(spill_size(32, 0) == 16 * MiB);
    assert(spill_size(32, 48 * MiB) == 4 * MiB);
    assert(spill_size(16 * MiB, 0) == 16 * MiB);
    assert(spill_size(21 * MiB + 1, 64 * MiB) == 22 * MiB);
    puts("6240 index ranges, batch thresholds and spill sizing passed");
}
