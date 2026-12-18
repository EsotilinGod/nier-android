#include "nvn_mali_geometry.h"
#include <cassert>
#include <vector>
using namespace nx::nvn;
struct Copy { uint64_t offset; uint8_t* ptr; };
struct Entry { uint64_t size; Copy upload; };

int main() {
    geometry::Pages<Entry> pages;
    std::vector<uint8_t> bytes(160000, 3);
    const uintptr_t base = 0x1ff00;
    Copy out{};
    {
        Entry parent{bytes.size(), {256, bytes.data()}};
        pages.add(base, parent);
        for (unsigned i=1; i<=12; ++i) {
            Entry small{5000, {0,bytes.data()}};
            // A smaller, nearby copy must not displace the wider range.
            pages.add(base + 512*i, small);
        }
        assert(pages.find(base+65536, 4096, 16, 65536, out));
        assert(out.offset==65792 && out.ptr==bytes.data()+65536);
        assert(pages.find(base+8192, 160000-8192, 16, 0, out));
        assert(!pages.find(base+8192, 160001-8192, 16, 0, out));
        assert(!pages.find(base+1, 4096, 16, 0, out));
        assert(!pages.find(base+16, 4096, 16, 273, out));
        assert(!pages.find(base-16, 4096, 16, 0, out));
        geometry::invalidate();
    }
    assert(!pages.find(base+65536, 4096, 16, 0, out));
    std::vector<uint16_t> indices(256, 5);
    indices[10] = UINT16_MAX;
    indices[200] = 55;
    auto ptr = reinterpret_cast<const uint8_t*>(indices.data());
    assert(geometry::bounds(ptr,256,2).hi==55);
    assert(geometry::bounds(ptr,256,2).lo==5 && geometry::saved_scans==1);
    assert(geometry::bounds(ptr,128,2).hi==5);
    assert(geometry::bounds(ptr,256,1).lo==0);
    geometry::invalidate();
    indices[200]=99;
    assert(geometry::bounds(ptr,256,2).hi==99 && geometry::saved_scans==1);
}
