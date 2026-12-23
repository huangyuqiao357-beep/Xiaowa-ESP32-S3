#pragma once

#include "display/display_activity.h"
#include "wall_e_face_renderer.h"

namespace WallEFace {
// Small pure value object. The display serializes updates in a short critical
// section; no LVGL, allocation, network, audio or device-state mutation here.
class Controller {
public:
    constexpr void OnActivity(DisplayActivity event) {
        switch (event) {
            case DisplayActivity::Idle:
                phase_ = Phase::Idle;
                reply_stopped_ = true;
                if (!reply_expected_ && !playing_) {
                    mood_ = Expression::Normal;
                }
                break;
            case DisplayActivity::Listening:
                phase_ = Phase::Listening;
                sleeping_ = false;
                if (!reply_expected_) {
                    mood_ = Expression::Normal;
                }
                break;
            case DisplayActivity::Thinking:
                phase_ = Phase::Thinking;
                sleeping_ = false;
                mood_ = Expression::Normal;
                break;
            case DisplayActivity::ReplyQueued:
                phase_ = Phase::Thinking;
                reply_expected_ = true;
                reply_stopped_ = false;
                playing_ = false;
                sleeping_ = false;
                break;
            case DisplayActivity::PlaybackStarted:
                // Ignore local wake/alert sounds unless a reply was queued.
                if (reply_expected_) {
                    playing_ = true;
                }
                break;
            case DisplayActivity::PlaybackDrained:
                playing_ = false;
                if (reply_stopped_) {
                    reply_expected_ = false;
                    mood_ = Expression::Normal;
                }
                break;
            case DisplayActivity::ReplyStopped:
                reply_stopped_ = true;
                // The main loop separately reports an observed queue drain.
                break;
            case DisplayActivity::Sleep:
                sleeping_ = true;
                break;
            case DisplayActivity::Wake:
                sleeping_ = false;
                break;
            case DisplayActivity::Cancel:
                phase_ = Phase::Idle;
                mood_ = Expression::Normal;
                reply_expected_ = false;
                reply_stopped_ = true;
                playing_ = false;
                sleeping_ = false;
                break;
        }
    }

    constexpr void SetMood(Expression mood) {
        // Cloud moods belong to the current turn, never to an idle/cancelled UI.
        if (phase_ == Phase::Idle && !reply_expected_ && !playing_) {
            return;
        }
        if (mood == Expression::Normal || mood == Expression::Happy ||
            mood == Expression::Surprised || mood == Expression::Angry) {
            mood_ = mood;
        }
    }

    constexpr Expression Current() const {
        if (playing_) {
            return mood_ == Expression::Normal ? Expression::Speaking : mood_;
        }
        if (reply_expected_ || phase_ == Phase::Thinking) {
            return Expression::Thinking;
        }
        if (phase_ == Phase::Listening) {
            return Expression::Listening;
        }
        return sleeping_ ? Expression::Sleepy : mood_;
    }

private:
    enum class Phase : uint8_t { Idle, Listening, Thinking };
    Phase phase_ = Phase::Idle;
    Expression mood_ = Expression::Normal;
    bool reply_expected_ = false;
    bool reply_stopped_ = true;
    bool playing_ = false;
    bool sleeping_ = false;
};
}  // namespace WallEFace
