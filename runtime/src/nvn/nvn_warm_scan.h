#pragma once
#include <cstddef>
#include <cstdint>

namespace nx::nvn {

// The shader cache only grows. After one full pass without a new shader,
// every unresolved key must still be missing at least one stage. Resume
// from the current cursor on publication, including during a partial pass.
class WarmScan {
    std::uint64_t seen_ = 0;
    std::size_t left_ = 0;
    std::size_t cursor_ = 0;
public:
    bool ready(std::uint64_t generation, std::size_t count) {
        if (generation != seen_) {
            seen_ = generation;
            left_ = count;
        }
        return left_ != 0;
    }

    // Call only after checking the time and worker budgets.
    bool next(std::size_t count, std::size_t& index) {
        if (!left_) return false;
        --left_;
        index = cursor_;
        if (++cursor_ == count) cursor_ = 0;
        return true;
    }
};

}  // namespace nx::nvn
