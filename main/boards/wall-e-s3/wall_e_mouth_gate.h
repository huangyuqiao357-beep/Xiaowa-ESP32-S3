#pragma once
#include "display/display_activity.h"

namespace WallEFace {
// A local visual hint, NOT authentication of id=0 audio source sessions.
// No audio query/lock. Caller uses the display's existing controller critical section.
class MouthGate {
public:
    constexpr void Observe(DisplayActivity event) {
        switch (event) {
            case DisplayActivity::ReplyQueued:
                eligible_ = clean_boundary_ && !pending_;
                clean_boundary_ = false;
                pending_ = true;
                active_ = false;
                started_ = false;
                break;
            case DisplayActivity::PlaybackStarted:
                active_ = pending_ && eligible_;
                if (pending_) started_ = true;
                break;
            case DisplayActivity::ReplyStopped:
                // Conservative: stop movement at the cloud stop, even if tail audio
                // is still draining. A late start cannot re-open this turn.
                active_ = false;
                pending_ = false;
                break;
            case DisplayActivity::PlaybackDrained:
                // ResetDecoder may report an initially empty queue before the
                // first sample. That is not proof this queued reply ended.
                if (pending_ && !started_) {
                    active_ = false;
                    break;
                }
                active_ = false;
                pending_ = false;
                eligible_ = false;
                started_ = false;
                clean_boundary_ = true;
                break;
            case DisplayActivity::Cancel:
            case DisplayActivity::Sleep:
                active_ = false;
                pending_ = false;
                eligible_ = false;
                started_ = false;
                clean_boundary_ = false;
                break;
            case DisplayActivity::Idle:
            case DisplayActivity::Listening:
            case DisplayActivity::Thinking:
                active_ = false;
                break;
            default:
                break;
        }
    }
    constexpr bool Allowed() const { return active_; }
private:
    bool clean_boundary_ = true, pending_ = false, eligible_ = false, active_ = false;
    bool started_ = false;
};
}  // namespace WallEFace
