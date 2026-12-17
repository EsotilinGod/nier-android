#include "nvn_warm_scan.h"
#include <cassert>
#include <cstdio>

int main() {
    nx::nvn::WarmScan scan;
    constexpr size_t count = 257;
    size_t i = 0, checks = 0;
    assert(!scan.ready(0, count));
    for (int submit = 0; submit < 1000; ++submit) {
        if (!scan.ready(1, count)) continue;
        for (int j = 0; j < 64 && scan.next(count, i); ++j) {
            assert(i == checks);
            ++checks;
        }
    }
    assert(checks == count);
    std::printf("%zu records checked vs 64000 in the previous loop\n", checks);
    assert(scan.ready(2, count));
    assert(scan.next(count, i) && i == 0);
    // New shader halfway through a pass. Cover every record again.
    assert(scan.ready(3, count));
    for (size_t n = 1; n <= count; ++n) {
        assert(scan.next(count, i));
        assert(i == n % count);
    }
    assert(!scan.next(count, i));
    assert(!scan.ready(3, count));
    nx::nvn::WarmScan empty;
    assert(!empty.ready(1, 0));
}
