#pragma once
#include <cstdint>
#include <limits>
// Single-owner monotonic deadline. Zero generation is invalid. Overflow refuses
// to arm instead of aliasing an earlier deadline. Durations are microseconds.
class DisplayDeadline {
public:
    constexpr uint64_t Arm(uint64_t now, uint64_t duration) {
        if (generation_ == std::numeric_limits<uint64_t>::max()) {
            active_ = false;
            return 0;
        }
        ++generation_;
        deadline_ = duration > std::numeric_limits<uint64_t>::max() - now
            ? std::numeric_limits<uint64_t>::max() : now + duration;
        active_ = true;
        return generation_;
    }
    constexpr void Cancel() { active_ = false; }
    constexpr bool Expired(uint64_t generation, uint64_t now) const {
        return active_ && generation != 0 && generation == generation_ && now >= deadline_;
    }
    constexpr bool Expired(uint64_t now) const { return Expired(generation_, now); }
private:
    uint64_t generation_ = 0, deadline_ = 0;
    bool active_ = false;
};
