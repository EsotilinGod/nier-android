#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>


namespace nx::nvn::mali10 {
inline std::string driverInfo;
inline std::string cacheFile(uint32_t vendor, uint32_t device, uint32_t version,
                             const uint8_t* uuid, const std::string& info) {
    uint64_t id = 14695981039346656037ull;
    for (unsigned char c : info) id = (id ^ c) * 1099511628211ull;
    char prefix[90];
    std::snprintf(prefix, sizeof prefix, "/pipelines_%08x_%08x_%08x_%016llx_",
                  vendor, device, version, (unsigned long long)id);
    std::string file(prefix);
    const char* hex = "0123456789abcdef";
    for (int i = 0; i < 16; ++i) {
        file += hex[uuid[i] >> 4];
        file += hex[uuid[i] & 15];
    }
    return file + ".bin";
}

}  // namespace nx::nvn::mali10
