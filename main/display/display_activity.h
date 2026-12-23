#pragma once

#include <cstdint>

// Optional observational UI events. These never drive the device state machine.
enum class DisplayActivity : uint8_t {
    Idle, Listening, Thinking, ReplyQueued, PlaybackStarted, PlaybackDrained,
    ReplyStopped, Sleep, Wake, Cancel
};

// Notification content already has a nonzero playback id; its local lead-in
// chime has id zero. Ordinary conversation TTS keeps using id zero unchanged.
constexpr bool ShouldReportUiPlayback(bool notifying, uint32_t playback_id) {
    return !notifying || playback_id != 0;
}
