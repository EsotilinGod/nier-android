#pragma once
#include <cstdint>

namespace nx::nvn::vis11 {
// All component draws must fit one query in one render pass. Never let
// a partial query, another depth target, or an unknown target hide a mesh.
struct Group {
    int32_t query = -1;
    uint64_t depth = 0;
    uint32_t draws = 0;
    bool active = false, invalid = false;
    bool begin(uint64_t target, int32_t next) {
        ++draws;
        if (!target || invalid || (draws > 1 && (!active || target != depth))) {
            invalid = true;
            return false;
        }
        if (active) return false;
        if (next < 0) { invalid = true; return false; }
        query = next;
        depth = target;
        active = true;
        return true;
    }
    int32_t end() {
        if (!active) return -1;
        active = false;
        return query;
    }
    int32_t result() const {
        return !active && !invalid && draws && depth ? query : -1;
    }
};
inline bool eligible(uint64_t depth, uint64_t current, bool color) {
    return depth && depth == current && color;
}
} // namespace nx::nvn::vis11
