#pragma once
#include <cstdint>
// Payload pointers are swapped separately under the same producer mutex. This
// value protocol is allocation-free; a producer arriving after Take stays dirty.
class DisplayIntentFlags {
public:
    enum : uint8_t { Status = 1, Notification = 2, Preview = 4 };
    constexpr void SubmitStatus() { pending_ = (pending_ & ~Notification) | Status; }
    constexpr void SubmitNotification() { pending_ |= Notification; }
    constexpr void SubmitPreview() { pending_ |= Preview; }
    constexpr uint8_t Take() { auto result = pending_; pending_ = 0; return result; }
private:
    uint8_t pending_ = 0;
};
