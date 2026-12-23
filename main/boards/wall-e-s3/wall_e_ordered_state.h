#pragma once
#include "wall_e_face_controller.h"
#include <cstddef>
#include <cstdint>
#include <limits>

namespace WallEFace {
// Caller serializes entry/consume with the same bounded critical section.
// Every input is reduced exactly once. The ring journals visual projections,
// never audio data or unbounded text. Overflow fast-forwards to the reduced
// snapshot, so intermediate frames may be omitted but semantics are retained.
class OrderedState {
public:
    constexpr bool SubmitActivity(DisplayActivity activity) {
        if (!CanSubmit()) return false;
        if (activity == DisplayActivity::ReplyQueued || activity == DisplayActivity::Cancel) {
            if (generation_ == std::numeric_limits<uint64_t>::max()) return false;
            ++generation_;
        }
        controller_.OnActivity(activity);
        return Publish(controller_.Current());
    }
    constexpr bool SubmitStampedActivity(DisplayActivity activity, uint64_t epoch,
                                         uint64_t generation) {
        if (epoch != epoch_ || generation != generation_) return false;
        return SubmitActivity(activity);
    }
    constexpr bool SubmitMood(Expression mood) {
        if (!CanSubmit()) return false;
        controller_.SetMood(mood);
        return Publish(controller_.Current());
    }
    constexpr bool SubmitExpression(Expression expression) {
        if (!CanSubmit() || expression >= Expression::Count) return false;
        return Publish(expression);
    }
    constexpr bool Consume(Expression& result) {
        if (closed_) return false;
        if (overflowed_) {
            result = latest_;
            size_ = 0;
            head_ = 0;
            overflowed_ = false;
            return true;
        }
        if (size_ == 0) return false;
        size_t count = size_ < kBatch ? size_ : kBatch;
        for (size_t i = 0; i < count; ++i) {
            result = ring_[head_];
            head_ = (head_ + 1) % kCapacity;
            --size_;
        }
        return true;
    }
    constexpr void Close() {
        closed_ = true;
        size_ = 0;
        overflowed_ = false;
        if (epoch_ != std::numeric_limits<uint64_t>::max()) ++epoch_;
    }
    constexpr Expression Current() const { return latest_; }
    constexpr uint64_t Epoch() const { return epoch_; }
    constexpr uint64_t Generation() const { return generation_; }
    constexpr uint64_t Sequence() const { return sequence_; }
    constexpr uint64_t OverflowCount() const { return overflow_count_; }
private:
    static constexpr size_t kCapacity = 32;
    static constexpr size_t kBatch = 16;
    constexpr bool CanSubmit() const {
        return !closed_ && sequence_ != std::numeric_limits<uint64_t>::max();
    }
    constexpr bool Publish(Expression expression) {
        ++sequence_;
        latest_ = expression;
        if (overflowed_ || size_ == kCapacity) {
            overflowed_ = true;
            if (overflow_count_ != std::numeric_limits<uint64_t>::max()) ++overflow_count_;
        } else {
            ring_[(head_ + size_) % kCapacity] = expression;
            ++size_;
        }
        return true;
    }
    Controller controller_;
    Expression ring_[kCapacity] = {};
    size_t head_ = 0, size_ = 0;
    Expression latest_ = Expression::Normal;
    uint64_t epoch_ = 1, generation_ = 0, sequence_ = 0, overflow_count_ = 0;
    bool overflowed_ = false, closed_ = false;
};
}  // namespace WallEFace
