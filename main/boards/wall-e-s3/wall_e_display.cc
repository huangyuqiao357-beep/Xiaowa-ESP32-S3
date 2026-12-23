#include "wall_e_display.h"
#include "wall_e_face_renderer.h"

#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_random.h>
#include <freertos/task.h>
#include <cstring>
#include <cstdlib>
#include <new>

namespace {
constexpr const char* kTag = "WallEDisplay";
}

void WallEDisplay::SetupUI() {
    if (IsSetupUICalled()) {
        return;
    }
    SpiLcdDisplay::SetupUI();
    if (!IsSetupUICalled()) {
        ESP_LOGW(kTag, "Parent UI setup incomplete; deferring face setup");
        return;
    }

    // Fallback UI must also consume pending intents. One service timer, no new task.
    {
        DisplayLockGuard lock(this);
        if (!lock) return;
        refresh_timer_ = lv_timer_create([](lv_timer_t* timer) {
            static_cast<WallEDisplay*>(lv_timer_get_user_data(timer))->RefreshExpression();
        }, 33, this);
        if (!refresh_timer_) {
            ESP_LOGE(kTag, "Service timer unavailable; display intents cannot be serviced");
            return;
        }
    }
    service_available_.store(true);
    // Force only this one buffer into PSRAM; never take the audio/DMA SRAM
    // reserve if allocation fails. Keep the original UI working on failure.
    auto* pixels = static_cast<uint16_t*>(
        heap_caps_malloc(WallEFace::kBufferBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (pixels == nullptr) {
        ESP_LOGW(kTag, "NORMAL PSRAM allocation failed; retaining original UI");
        return;
    }
    WallEFace::RenderNormal(pixels, WallEFace::kPixelCount);

    DisplayLockGuard lock(this);
    if (!lock || emoji_box_ == nullptr ||
        lv_draw_buf_width_to_stride(WallEFace::kWidth, LV_COLOR_FORMAT_RGB565) !=
            WallEFace::kWidth * sizeof(uint16_t)) {
        heap_caps_free(pixels);
        ESP_LOGW(kTag, "NORMAL UI/stride unavailable; retaining original UI");
        return;
    }
    auto* canvas = lv_canvas_create(emoji_box_);
    if (canvas == nullptr) {
        heap_caps_free(pixels);
        ESP_LOGW(kTag, "NORMAL canvas allocation failed; retaining original UI");
        return;
    }
    lv_canvas_set_buffer(canvas, pixels, WallEFace::kWidth, WallEFace::kHeight,
                         LV_COLOR_FORMAT_RGB565);
    lv_obj_set_size(emoji_box_, WallEFace::kWidth, WallEFace::kHeight);
    lv_obj_align(emoji_box_, LV_ALIGN_TOP_LEFT, WallEFace::kLeft, WallEFace::kTop);
    lv_obj_set_pos(canvas, 0, 0);

    // Touch only the central emoji layer; bars, subtitles and notifications keep
    // their original objects, stacking order and inherited handlers.
    if (emoji_label_ != nullptr) {
        lv_obj_add_flag(emoji_label_, LV_OBJ_FLAG_HIDDEN);
    }
    if (emoji_image_ != nullptr) {
        lv_obj_add_flag(emoji_image_, LV_OBJ_FLAG_HIDDEN);
    }
    face_pixels_ = pixels;
    face_canvas_ = canvas;
    animator_ = WallEFace::Animator(esp_random());
    face_ready_.store(true);
    ApplyFaceBackground();
    ESP_LOGI(kTag, "Eight faces with animation ready: 194x84 at (23,73), %u bytes PSRAM",
             static_cast<unsigned>(WallEFace::kBufferBytes));
}

void WallEDisplay::SetEmotion(const char* emotion) {
    if (!face_ready_.load()) {
        SpiLcdDisplay::SetEmotion(emotion);
        return;
    }
    if (emotion == nullptr) {
        return;
    }
    if (std::strcmp(emotion, "sleepy") == 0) {
        SetActivity(DisplayActivity::Sleep);
        return;
    }
    WallEFace::Expression mood;
    if (std::strcmp(emotion, "happy") == 0 || std::strcmp(emotion, "laughing") == 0) {
        mood = WallEFace::Expression::Happy;
    } else if (std::strcmp(emotion, "surprised") == 0 ||
               std::strcmp(emotion, "shocked") == 0) {
        mood = WallEFace::Expression::Surprised;
    } else if (std::strcmp(emotion, "angry") == 0) {
        mood = WallEFace::Expression::Angry;
    } else if (std::strcmp(emotion, "neutral") == 0 || std::strcmp(emotion, "normal") == 0) {
        SetActivity(DisplayActivity::Wake);
        mood = WallEFace::Expression::Normal;
    } else {
        // Network warnings/cancel and unsupported moods never become ANGRY.
        return;
    }
    taskENTER_CRITICAL(&controller_mux_);
    controller_.SubmitMood(mood);
    taskEXIT_CRITICAL(&controller_mux_);
}

void WallEDisplay::SetActivity(DisplayActivity activity) {
    if (!face_ready_.load()) {
        return;
    }
    taskENTER_CRITICAL(&controller_mux_);
    controller_.SubmitActivity(activity);
    mouth_gate_.Observe(activity);
    taskEXIT_CRITICAL(&controller_mux_);
}

void WallEDisplay::SetExpression(WallEFace::Expression expression) {
    if (expression < WallEFace::Expression::Count) {
        taskENTER_CRITICAL(&controller_mux_);
        controller_.SubmitExpression(expression);
        taskEXIT_CRITICAL(&controller_mux_);
    }
}

void WallEDisplay::RefreshExpression() {
    // lv_timer_handler runs in the existing LVGL task under its recursive lock.
    // One frame at most per service tick. No audio query/lock or frame allocation.
    service_task_.store(xTaskGetCurrentTaskHandle());
    ServiceIntents();
    if (!face_ready_.load() || !service_available_.load() ||
        face_canvas_ == nullptr || face_pixels_ == nullptr) {
        return;
    }
    auto expression = animation_expression_;
    bool speaking_allowed;
    taskENTER_CRITICAL(&controller_mux_);
    controller_.Consume(expression);
    speaking_allowed = mouth_gate_.Allowed();
    taskEXIT_CRITICAL(&controller_mux_);
    // Retain the consumed intention even while the preview hides the canvas.
    animation_expression_ = expression;
    if (emoji_box_ && lv_obj_has_flag(emoji_box_, LV_OBJ_FLAG_HIDDEN)) {
        return;
    }
    const uint64_t now = static_cast<uint64_t>(esp_timer_get_time()) / 1000;
    if (expression == displayed_ && speaking_allowed == displayed_speaking_allowed_ &&
        now < next_animation_ms_) {
        return;
    }
    const auto pose = animator_.Sample(expression, now, speaking_allowed);
    if (expression == displayed_ && pose.closure == displayed_pose_.closure &&
        pose.gaze == displayed_pose_.gaze && pose.mouth == displayed_pose_.mouth) {
        return;
    }
    const int64_t start = esp_timer_get_time();
    if (WallEFace::RenderAnimated(expression, pose, face_pixels_, WallEFace::kPixelCount)) {
        displayed_ = expression;
        displayed_pose_ = pose;
        displayed_speaking_allowed_ = speaking_allowed;
        lv_obj_invalidate(face_canvas_);
        // Bounded backoff only when rendering itself consumed >20ms. Elapsed-time
        // sampling skips missed frames, never catches up with a blocking loop.
        next_animation_ms_ = esp_timer_get_time() - start > 20000 ? now + 66 : 0;
    }
}

DisplayCloseResult WallEDisplay::Shutdown(uint32_t timeout_ms) {
    (void)timeout_ms;
    // Public SPI drain has an unbounded wait. No proven bounded DMA/callback
    // barrier exists here. Do not enter Closing, delete UI, or release ownership.
    return DisplayCloseResult::NotSupportedRetained;
}

WallEDisplay::~WallEDisplay() {
    // Board owns this object for application lifetime. C++ cannot cancel delete
    // by returning from a destructor: stop before member/base destructors run.
    ESP_LOGE(kTag, "Unsafe display deletion: bounded SPI drain is unsupported");
    std::abort();
}

void WallEDisplay::SetStatus(const char* text) {
    if (!service_available_.load()) { SpiLcdDisplay::SetStatus(text); return; }
    if (!text) return;
    auto pending = std::unique_ptr<TextIntent>(new (std::nothrow) TextIntent{text, 0});
    if (!pending) { ESP_LOGE(kTag, "Status intent allocation failed"); return; }
    std::unique_ptr<TextIntent> cancelled_notification;
    { std::lock_guard<std::mutex> guard(intent_mutex_);
      status_intent_.swap(pending); cancelled_notification.swap(notification_intent_);
      intent_flags_.SubmitStatus(); }
}
void WallEDisplay::ShowNotification(const std::string& text, int duration_ms) {
    ShowNotification(text.c_str(), duration_ms);
}
void WallEDisplay::ShowNotification(const char* text, int duration_ms) {
    if (!service_available_.load()) { SpiLcdDisplay::ShowNotification(text, duration_ms); return; }
    if (!text) return;
    auto pending = std::unique_ptr<TextIntent>(new (std::nothrow) TextIntent{text, duration_ms});
    if (!pending) { ESP_LOGE(kTag, "Notification intent allocation failed"); return; }
    { std::lock_guard<std::mutex> guard(intent_mutex_); notification_intent_.swap(pending); intent_flags_.SubmitNotification(); }
}
void WallEDisplay::SetPreviewImage(std::unique_ptr<LvglImage> image) {
    if (!service_available_.load()) { SpiLcdDisplay::SetPreviewImage(std::move(image)); return; }
    { std::lock_guard<std::mutex> guard(intent_mutex_);
      preview_intent_.swap(image); intent_flags_.SubmitPreview(); }
}
void WallEDisplay::SetHideSubtitle(bool hide) {
    if (!service_available_.load()) { SpiLcdDisplay::SetHideSubtitle(hide); return; }
    std::lock_guard<std::mutex> guard(intent_mutex_);
    subtitle_value_ = hide; subtitle_dirty_ = true;
}
void WallEDisplay::SetPowerSaveMode(bool on) {
    // Preserve the original synchronous clear before later caller subtitles.
    // This inherited path remains a documented single-owner exception.
    SpiLcdDisplay::SetChatMessage("system", "");
    SetEmotion(on ? "sleepy" : "neutral");
}
void WallEDisplay::UpdateStatusBar(bool all) {
    if (!service_available_.load()) { SpiLcdDisplay::UpdateStatusBar(all); return; }
    std::lock_guard<std::mutex> guard(intent_mutex_);
    statusbar_all_ = statusbar_all_ || all; statusbar_dirty_ = true;
}
bool WallEDisplay::SetTextFont(std::shared_ptr<LvglFont> font) {
    if (!service_available_.load()) return SpiLcdDisplay::SetTextFont(std::move(font));
    if (!font) return false;
    // Acceptance means queued; validation/application happens on the owner.
    { std::lock_guard<std::mutex> guard(intent_mutex_); font_intent_.swap(font); }
    return true;
}
void WallEDisplay::ApplyFaceBackground() {
    if (!face_ready_.load()) return;  // Keep the original UI on canvas failure.
    // The parent light theme paints a full-screen container behind the canvas.
    // Reapply this board's black surround after setup and theme/asset refresh.
    for (auto* object : {lv_screen_active(), container_, top_bar_, bottom_bar_}) {
        if (!object) continue;
        lv_obj_set_style_bg_image_src(object, nullptr, 0);
        lv_obj_set_style_bg_color(object, lv_color_black(), 0);
        lv_obj_set_style_text_color(object, lv_color_white(), 0);
    }
    for (auto* label : {network_label_, status_label_, notification_label_,
                        mute_label_, battery_label_, chat_message_label_}) {
        if (label) lv_obj_set_style_text_color(label, lv_color_white(), 0);
    }
}

void WallEDisplay::SetTheme(Theme* theme) {
    if (!service_available_.load()) { SpiLcdDisplay::SetTheme(theme); return; }
    // The inherited font transaction calls virtual SetTheme and then releases
    // previous font owners. On the LVGL owner it must bind styles synchronously.
    if (service_task_.load() == xTaskGetCurrentTaskHandle()) {
        SpiLcdDisplay::SetTheme(theme);
        DisplayLockGuard lock(this);
        if (lock) ApplyFaceBackground();
        return;
    }
    std::lock_guard<std::mutex> guard(intent_mutex_);
    theme_intent_ = theme; theme_dirty_ = true;
}

void WallEDisplay::ServiceIntents() {
    std::unique_ptr<TextIntent> status, notification;
    std::unique_ptr<LvglImage> preview;
    std::shared_ptr<LvglFont> font;
    bool preview_dirty, subtitle_dirty, subtitle, power_dirty, power;
    bool statusbar_dirty, all, theme_dirty; Theme* theme;
    {
        std::lock_guard<std::mutex> guard(intent_mutex_);
        status.swap(status_intent_); notification.swap(notification_intent_);
        preview.swap(preview_intent_);
        font.swap(font_intent_);
        preview_dirty = (intent_flags_.Take() & DisplayIntentFlags::Preview) != 0;
        subtitle_dirty = subtitle_dirty_; subtitle = subtitle_value_; subtitle_dirty_ = false;
        power_dirty = power_dirty_; power = power_value_; power_dirty_ = false;
        statusbar_dirty = statusbar_dirty_; all = statusbar_all_;
        statusbar_dirty_ = false; statusbar_all_ = false;
        theme_dirty = theme_dirty_; theme = theme_intent_; theme_dirty_ = false;
    }
    // No mailbox lock is held across LVGL calls, payload destruction or logs.
    if (font && !SpiLcdDisplay::SetTextFont(std::move(font)))
        ESP_LOGE(kTag, "Queued font application failed");
    if (theme_dirty && theme) {
        SpiLcdDisplay::SetTheme(theme);
        ApplyFaceBackground();
    }
    if (subtitle_dirty) SpiLcdDisplay::SetHideSubtitle(subtitle);
    (void)power_dirty; (void)power;
    if (statusbar_dirty) SpiLcdDisplay::UpdateStatusBar(all);
    if (status && status_label_ && notification_label_) {
        lv_label_set_text(status_label_, status->text.c_str());
        lv_obj_remove_flag(status_label_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(notification_label_, LV_OBJ_FLAG_HIDDEN);
        notification_deadline_.Cancel();
    }
    const uint64_t now = esp_timer_get_time();
    if (notification && notification_label_ && status_label_) {
        lv_label_set_text(notification_label_, notification->text.c_str());
        lv_obj_remove_flag(notification_label_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(status_label_, LV_OBJ_FLAG_HIDDEN);
        notification_deadline_.Arm(now, notification->duration_ms > 0
            ? static_cast<uint64_t>(notification->duration_ms) * 1000 : 0);
    }
    if (notification_deadline_.Expired(now) && notification_label_ && status_label_) {
        lv_obj_add_flag(notification_label_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(status_label_, LV_OBJ_FLAG_HIDDEN);
        notification_deadline_.Cancel();
    }
    if (preview_dirty && preview_image_ && emoji_box_) {
        if (preview) {
            // Owner applies synchronously; no async decode completion can publish
            // through this path. External async producers remain an explicit B.
            preview_image_cached_ = std::move(preview);
            auto dsc = preview_image_cached_->image_dsc();
            lv_image_set_src(preview_image_, dsc);
            if (dsc->header.w) lv_image_set_scale(preview_image_, 128 * width_ / dsc->header.w);
            if (gif_controller_) gif_controller_->Stop();
            lv_obj_add_flag(emoji_box_, LV_OBJ_FLAG_HIDDEN);
            lv_obj_remove_flag(preview_image_, LV_OBJ_FLAG_HIDDEN);
            preview_deadline_.Arm(now, PREVIEW_IMAGE_DURATION_MS * 1000ULL);
        } else {
            preview_deadline_.Cancel();
            lv_obj_remove_flag(emoji_box_, LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_flag(preview_image_, LV_OBJ_FLAG_HIDDEN);
            preview_image_cached_.reset();
            if (gif_controller_) gif_controller_->Start();
        }
    }
    if (preview_deadline_.Expired(now)) {
        preview_deadline_.Cancel();
        lv_obj_remove_flag(emoji_box_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(preview_image_, LV_OBJ_FLAG_HIDDEN);
        preview_image_cached_.reset();
        if (gif_controller_) gif_controller_->Start();
    }
}
