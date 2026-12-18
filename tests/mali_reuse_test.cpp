#include "nvn_reuse.h"
#include <cassert>
#include <cstdio>
#include <random>
#include <map>
#include <vector>

using namespace nx::nvn::reuse;

int main() {
    assert(covers(256, 8192, 7936, 0, 256, 16));
    assert(!covers(256, 8192, 7937, 0, 256, 16));
    assert(!covers(256, 8192, 4096, 0, 512, 16));
    assert(!covers(255, 8192, 4096, 0, 0, 16));
    assert(!covers(16, 8192, 4096, UINT64_MAX - 1, 0, 16));
    assert(!covers(8193, 8192, 1, 0, 0, 16));
    for (uint32_t m = 0; m <= 65535; ++m) {
        uint32_t emitted = 0, calls = 0, expected = 0;
        for (int i = 0; i < 16; ++i)
            if ((m >> i & 1) && (!i || !(m >> (i - 1) & 1))) ++expected;
        adjacent(m, [&](uint32_t first, uint32_t n) {
            assert(n && first + n <= 16);
            uint32_t bits = ((1u << n) - 1) << first;
            assert(!(emitted & bits));
            emitted |= bits;
            ++calls;
        });
        assert(emitted == m && calls == expected);
    }
    std::mt19937 rng(407);
    constexpr uint64_t ring = 65536;
    for (unsigned i = 0; i < 100000; ++i) {
        uint64_t p = (rng() % 256) * 256;
        uint64_t sz = (1 + rng() % ((ring - p) / 16)) * 16;
        uint64_t head = (rng() % (ring * 4)) * 16;
        auto pos = ring_start(head, sz, ring, p);
        assert(pos >= head && pos % 16 == 0 && pos % ring >= p && pos % ring + sz <= ring);
        if (head % ring + sz <= ring && head % ring >= p) assert(head == pos);
    }
    for (int trial = 0; trial < 10000; ++trial) {
        std::map<uintptr_t, uint64_t> ranges;
        uint64_t longest = 0;
        for (int i = 0; i < 64; ++i) {
            const uint64_t n = 1 + rng() % 4096;
            ranges[rng() % 65536] = n;
            longest = std::max(longest, n);
        }
        auto expected = ranges;
        const uintptr_t q = rng() % 65536, end = q + 1 + rng() % 4096;
        std::erase_if(expected, [&](const auto& e) { return e.first < end && e.first + e.second > q; });
        auto it = ranges.lower_bound(end);
        while (it != ranges.begin()) {
            --it;
            if (outside(it->first, q, longest)) break;
            if (!outside(it->first, q, it->second)) it = ranges.erase(it);
        }
        assert(expected == ranges);
    }
    ConstantsIndex idx;
    for (unsigned i = 0; i < 256; ++i) idx.add(42, i);
    unsigned count = 0;
    for (unsigned link = idx.heads[42]; link; link = idx.next[link - 1]) assert(link == 256 - count++);
    assert(count == 256);
    idx.clear();
    assert(!idx.heads[42]);
    puts("65536 binding masks, 100000 ring placements, 10000 invalidations and collision chain passed");
}
