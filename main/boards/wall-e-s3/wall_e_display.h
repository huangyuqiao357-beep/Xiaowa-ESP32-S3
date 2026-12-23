#pragma once

#include "display/lcd_display.h"
#include "wall_e_ordered_state.h"
#include "wall_e_face_animation.h"
#include "wall_e_mouth_gate.h"
#include "display/display_deadline.h"
#include "display/display_intent_flags.h"
#include <mutex>

#include <atomic>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

// Only the central face is owned here. Parent UI and panel IO are unchanged.
class WallEDisplay : public SpiLcdDisplay {
public:
    using SpiLcdDisplay::SpiLcdDisplay;
    ~WallEDisplay() override;

    void SetupUI() override;
    DisplayCloseResult Shutdown(uint32_t timeout_ms = 0) override;
    void SetStatus(const char* status) override;
    void ShowNotification(const char* text, int duration_ms = 3000) override;
    void ShowNotification(const std::string& text, int duration_ms = 3000) override;
    void SetPreviewImage(std::unique_ptr<LvglImage> image) override;
    void SetHideSubtitle(bool hide) override;
    void SetPowerSaveMode(bool on) override;
    void UpdateStatusBar(bool update_all = false) override;
    void SetTheme(Theme* theme) override;
    bool SetTextFont(std::shared_ptr<LvglFont> font) override;
    void SetEmotion(const char* emotion) override;
    void SetActivity(DisplayActivity activity) override;
    bool SupportsActivityUpdates() const override { return face_ready_.load(); }
    // Explicit static display control; the next activity/mood event takes over.
    void SetExpression(WallEFace::Expression expression);

private:
    // Caller holds the LVGL lock; only applies after the face owns its layer.
    void ApplyFaceBackground();
    void RefreshExpression();
    lv_obj_t* face_canvas_ = nullptr;
    uint16_t* face_pixels_ = nullptr;
    lv_timer_t* refresh_timer_ = nullptr;
    void ServiceIntents();
    struct TextIntent { std::string text; int duration_ms; };
    std::mutex intent_mutex_;
    std::unique_ptr<TextIntent> status_intent_, notification_intent_;
    std::unique_ptr<LvglImage> preview_intent_;
    DisplayIntentFlags intent_flags_;
    std::shared_ptr<LvglFont> font_intent_;
    std::atomic<TaskHandle_t> service_task_{nullptr};
    std::atomic<bool> service_available_{false};
    bool subtitle_dirty_ = false, subtitle_value_ = false;
    bool power_dirty_ = false, power_value_ = false;
    bool statusbar_dirty_ = false, statusbar_all_ = false;
    bool theme_dirty_ = false;
    Theme* theme_intent_ = nullptr; // Manager owns themes for application lifetime.
    DisplayDeadline notification_deadline_, preview_deadline_;
    WallEFace::OrderedState controller_;
    portMUX_TYPE controller_mux_ = portMUX_INITIALIZER_UNLOCKED;
    WallEFace::Expression displayed_ = WallEFace::Expression::Normal;
    // All animation state is owned by the existing LVGL service callback.
    WallEFace::Animator animator_{1};
    WallEFace::AnimationPose displayed_pose_{};
    WallEFace::Expression animation_expression_ = WallEFace::Expression::Normal;
    WallEFace::MouthGate mouth_gate_;
    uint64_t next_animation_ms_ = 0;
    bool displayed_speaking_allowed_ = false;
    std::atomic<bool> face_ready_{false};
};
