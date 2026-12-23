#pragma once
#include "wall_e_face_renderer.h"

namespace WallEFace {
struct AnimationPose {
    uint8_t closure = 0;
    int8_t gaze = 0;
    uint8_t mouth = 0;
    constexpr bool operator==(const AnimationPose& other) const {
        return closure == other.closure && gaze == other.gaze && mouth == other.mouth;
    }
    constexpr bool operator!=(const AnimationPose& other) const { return !(*this == other); }
};

namespace animation_detail {
// Integer smoothstep has zero slope at either end and exact endpoint values.
constexpr unsigned Ease(uint64_t elapsed, unsigned duration) {
    if (elapsed >= duration) return 255;
    const unsigned x = static_cast<unsigned>(elapsed * 255 / duration);
    return (x * x * (765 - 2 * x) + 32512) / 65025;
}
}

class Animator {
public:
    constexpr explicit Animator(uint32_t seed = 0x57414C4Cu) : random_(seed ? seed : 1) {}
    constexpr void ResetSeed(uint32_t seed) {
        random_ = seed ? seed : 1;
        initialized_ = false;
    }
    constexpr AnimationPose Sample(Expression expression, uint64_t now_ms, bool speaking_allowed) {
        if (!initialized_ || expression != expression_ || now_ms < last_ms_) {
            initialized_ = true;
            expression_ = expression;
            origin_ = now_ms;
            blink_at_ = now_ms;
            gaze_at_ = now_ms;
            blink_wait_ = 2400 + Next() % 3201;
            gaze_wait_ = 1200 + Next() % 2401;
            gaze_direction_ = (Next() & 1) ? 8 : -8;
            speaking_ = false;
        }
        last_ms_ = now_ms;
        AnimationPose pose{};
        if (expression == Expression::Normal) {
            uint64_t blink_elapsed = now_ms - blink_at_;
            if (blink_elapsed >= static_cast<uint64_t>(blink_wait_) + 260) {
                // Drop missed cycles. One state update per call, even after a long pause.
                blink_at_ = now_ms;
                blink_wait_ = 2400 + Next() % 3201;
                blink_elapsed = 0;
            }
            if (blink_elapsed >= blink_wait_) {
                const auto t = blink_elapsed - blink_wait_;
                pose.closure = static_cast<uint8_t>(t < 100 ? animation_detail::Ease(t,100) :
                    t < 140 ? 255 : 255 - animation_detail::Ease(t-140,120));
            }
            uint64_t gaze_elapsed = now_ms - gaze_at_;
            if (gaze_elapsed >= static_cast<uint64_t>(gaze_wait_) + 1200) {
                gaze_at_ = now_ms;
                gaze_wait_ = 1200 + Next() % 2401;
                gaze_direction_ = -gaze_direction_;
                gaze_elapsed = 0;
            }
            if (gaze_elapsed >= gaze_wait_) {
                const auto t = gaze_elapsed - gaze_wait_;
                const unsigned amount = t < 350 ? animation_detail::Ease(t,350) :
                    t < 650 ? 255 : 255 - animation_detail::Ease(t-650,550);
                pose.gaze = static_cast<int8_t>((gaze_direction_ * static_cast<int>(amount)) / 255);
            }
        } else if (expression == Expression::Speaking) {
            if (!speaking_allowed) {
                speaking_ = false;
            } else {
                if (!speaking_) { origin_ = now_ms; speaking_ = true; }
                const auto t = (now_ms - origin_) % 420;
                pose.mouth = static_cast<uint8_t>(t < 170 ? animation_detail::Ease(t,170) :
                    t < 210 ? 255 : t < 380 ? 255 - animation_detail::Ease(t-210,170) : 0);
            }
        }
        return pose;
    }
private:
    constexpr uint32_t Next() {
        random_ ^= random_ << 13;
        random_ ^= random_ >> 17;
        random_ ^= random_ << 5;
        return random_;
    }
    uint32_t random_;
    uint64_t origin_ = 0, last_ms_ = 0, blink_at_ = 0, gaze_at_ = 0;
    unsigned blink_wait_ = 0, gaze_wait_ = 0;
    int gaze_direction_ = 8;
    Expression expression_ = Expression::Normal;
    bool initialized_ = false, speaking_ = false;
};

// Draw directly into the caller's persistent 194x84 RGB565 canvas.
// Neutral NORMAL and fully open SPEAKING reuse the original raster exactly.
constexpr bool RenderAnimated(Expression expression, const AnimationPose& pose,
                              uint16_t* pixels, size_t capacity) {
    if (!Render(expression, pixels, capacity)) return false;
    if (expression == Expression::Normal) {
        const int gaze = pose.gaze < -8 ? -8 : pose.gaze > 8 ? 8 : pose.gaze;
        if (gaze != 0) {
            // Shift the existing iris/pupil raster, preserving the exact V4 circle rules.
            const int centers[] = {39,155};
            for (int center : centers) {
                for (int y=20; y<=64; ++y)
                    for (int x=center-22; x<=center+22; ++x)
                        detail::Pixel(pixels,x,y,0xFFFF);
                detail::Vertical(pixels,center+gaze,20,45,0x07FF);
                detail::CircleSides(pixels,center+gaze,42,22,3,0,0x07FF);
                detail::Vertical(pixels,center+gaze,31,23,0x0000);
                detail::CircleSides(pixels,center+gaze,42,11,3,0,0x0000);
            }
        }
        if (pose.closure != 0) {
            const int half_height = 42 - (40 * pose.closure + 127) / 255;
            for (int y=0; y<kHeight; ++y) {
                if (y >= 42-half_height && y < 42+half_height) continue;
                for (int x=0; x<kWidth; ++x) detail::Pixel(pixels,x,y,0);
            }
        }
    } else if (expression == Expression::Speaking && pose.mouth != 255) {
        // The mouth lives entirely in the gap between eyes.
        for (int y=56;y<79;++y)
            for (int x=89;x<105;++x) detail::Pixel(pixels,x,y,0);
        const int height = 3 + (20 * pose.mouth + 127) / 255;
        const int top = 67 - height/2;
        detail::Rounded(pixels,89,top,16,height,height < 14 ? height/2 : 7,0xFFE0);
        if (height >= 9) {
            const int inner = height > 10 ? height-10 : 1;
            detail::Rounded(pixels,93,top+6,8,inner,inner < 8 ? inner/2 : 4,0);
        }
    }
    return true;
}
} // namespace WallEFace

