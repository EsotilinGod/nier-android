#include "mali10.h"
#include <cassert>
#include <vector>
using namespace nx::nvn::mali10;
int main() {
    uint8_t uuid[16]{};
    auto a = cacheFile(1,2,3,uuid,"arm");
    assert(a == cacheFile(1,2,3,uuid,"arm"));
    assert(a != cacheFile(1,2,3,uuid,"v1.r44p1-malisx2"));
    assert(a != cacheFile(1,2,4,uuid,"arm"));
    uuid[15] = 1;
    assert(a != cacheFile(1,2,3,uuid,"arm"));
}
