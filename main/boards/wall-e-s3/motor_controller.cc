#include "motor_controller.h"
#include "config.h"

#include <driver/ledc.h>
#include <esp_log.h>
#include <esp_random.h>
#include <esp_rom_sys.h>
#include <esp_timer.h>

namespace {
using namespace WallEHardware::PcbV11;
using D = MotorDirection;
constexpr char kTag[] = "WallEMotor";

constexpr bool IsPoweredMotion(MotorMode mode) {
    return mode == MotorMode::Phone || (kFourWheelDrive && mode == MotorMode::Voice);
}
constexpr auto kMode = LEDC_LOW_SPEED_MODE;
constexpr auto kTimer = LEDC_TIMER_1;
constexpr unsigned kPwmHz = 20000;
constexpr unsigned kPwmStopSettleUs = 2'000'000 / kPwmHz;
constexpr int64_t kReversePauseUs = 100'000;
constexpr int64_t kRampIntervalMs = 20;
constexpr unsigned kRampStep = 2;
constexpr unsigned kHighPulseRampStep = 8;
#ifdef DIRECT_PULSE_TEST
constexpr bool kDirectPulseTest = true;
#else
constexpr bool kDirectPulseTest = false;
#endif

struct Side {
    gpio_num_t pwm;
    gpio_num_t in1;
    gpio_num_t in2;
    ledc_channel_t channel;
    bool invert_forward;
};

// Electrical polarity placeholders until individual wheel direction is measured.
constexpr Side kLeft{kLeftPwm, kLeftIn1, kLeftIn2, LEDC_CHANNEL_2, false};
constexpr Side kRight{kRightPwm, kRightIn1, kRightIn2, LEDC_CHANNEL_3, false};

int64_t NowMs() { return esp_timer_get_time() / 1000; }

std::array<char, 33> MakeBootId() {
    std::array<uint8_t, 16> bytes{};
    esp_fill_random(bytes.data(), bytes.size());
    std::array<char, 33> id{};
    constexpr char alphabet[] = "0123456789abcdef";
    for (size_t i = 0; i < bytes.size(); ++i) {
        id[2 * i] = alphabet[bytes[i] >> 4];
        id[2 * i + 1] = alphabet[bytes[i] & 15];
    }
    return id;
}

esp_err_t SetDuty(const Side& side, unsigned percent) {
    const uint32_t duty = percent * 256 / 100;
    auto result = ledc_set_duty(kMode, side.channel, duty);
    if (result == ESP_OK) result = ledc_update_duty(kMode, side.channel);
    return result;
}

esp_err_t SetDirection(const Side& side, int direction) {
    if (side.invert_forward) direction = -direction;
    auto result = gpio_set_level(side.in1, direction > 0);
    if (result == ESP_OK) result = gpio_set_level(side.in2, direction < 0);
    return result;
}

constexpr int LeftDirection(D direction) {
    if (direction == D::Right) return 1;
    if (direction == D::Forward) return kFourWheelDrive ? -1 : 1;
    return direction == D::Backward ? (kFourWheelDrive ? 1 : -1) : 0;
}

constexpr int RightDirection(D direction) {
    if (direction == D::Forward || direction == D::Left) return 1;
    return direction == D::Backward ? -1 : 0;
}

std::string_view StripPunctuation(std::string_view text) {
    constexpr std::string_view kEndings[] = {" ", "\r", "\n", "\t", "。", "！", "!", "，", ","};
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) text.remove_prefix(1);
    for (bool removed = true; removed && !text.empty();) {
        removed = false;
        for (const auto ending : kEndings) {
            if (text.ends_with(ending)) {
                text.remove_suffix(ending.size());
                removed = true;
                break;
            }
        }
    }
    return text;
}
}  // namespace

MotorController& MotorController::Instance() {
    static MotorController controller;
    return controller;
}

void MotorController::Fail(const char* operation, int error) {
    const auto standby_error = gpio_set_level(kMotorStandby, 0);
    ESP_LOGE(kTag, "%s: %s; motor fault latched", operation, esp_err_to_name(error));
    if (standby_error != ESP_OK) {
        ESP_LOGE(kTag, "STBY software write failed: %s; hardware pull-down required",
                 esp_err_to_name(standby_error));
    }
    if (pwm_ready_) {
        for (const auto& side : {kLeft, kRight}) {
            const auto stop_error = ledc_stop(kMode, side.channel, 0);
            if (stop_error != ESP_OK) ESP_LOGE(kTag, "PWM stop: %s", esp_err_to_name(stop_error));
        }
        pwm_ready_ = false;
    }
    policy_.Fail();
    drive_enabled_ = false;
    applied_speed_ = 0;
    applied_direction_ = D::Stop;
}

void MotorController::PrepareBoot() {
    std::lock_guard guard(mutex_);
    if (boot_prepared_ || policy_.GetStatus().mode == MotorMode::Fault) return;
    // Keep the PWM pads free for LEDC. STBY and direction pads are GPIO-owned.
    auto result = gpio_set_level(kMotorStandby, 0);
    if (result == ESP_OK) {
        gpio_config_t gate{};
        gate.pin_bit_mask = 1ULL << kMotorStandby;
        gate.mode = GPIO_MODE_INPUT_OUTPUT;
        result = gpio_config(&gate);
    }
    gpio_config_t directions{};
    directions.mode = GPIO_MODE_OUTPUT;
    for (const auto pin : {kLeftIn1, kLeftIn2, kRightIn1, kRightIn2}) {
        if (result == ESP_OK) result = gpio_set_level(pin, 0);
        directions.pin_bit_mask |= 1ULL << pin;
    }
    if (result == ESP_OK) result = gpio_config(&directions);
    if (result != ESP_OK) {
        Fail("GPIO initialization", result);
        return;
    }
    boot_prepared_ = true;
    ESP_LOGI(kTag, "%s; STBY GPIO%d reads %d",
             kFourWheelDrive ? "FOUR_WHEEL_DRIVE=1" : (kLeftPairTest ? "LEFT_PAIR_TEST=1" : "MOTOR_TEST_MODE=1"),
             kMotorStandby, gpio_get_level(kMotorStandby));
    if constexpr (kDirectPulseTest) {
        ESP_LOGI(kTag, "DIRECT_PULSE_TEST=1; immediate pulse PWM, maximum %u%%",
                 MotorPolicy::kFourDrivePulseMaxSpeed);
    }
    if (gpio_get_level(kMotorStandby) != 0) Fail("STBY readback high", ESP_ERR_INVALID_STATE);
}

bool MotorController::Init() {
    std::lock_guard guard(mutex_);
    if (init_attempted_) return worker_ != nullptr && pwm_ready_;
    init_attempted_ = true;
    if (!boot_prepared_ || policy_.GetStatus().mode == MotorMode::Fault) return false;

    ledc_timer_config_t timer{};
    timer.speed_mode = kMode;
    timer.duty_resolution = LEDC_TIMER_8_BIT;
    timer.timer_num = kTimer;
    timer.freq_hz = kPwmHz;
    timer.clk_cfg = LEDC_AUTO_CLK;
    auto result = ledc_timer_config(&timer);
    if (result != ESP_OK) {
        Fail("LEDC timer initialization", result);
        return false;
    }
    for (const auto& side : {kLeft, kRight}) {
        ledc_channel_config_t channel{};
        channel.gpio_num = side.pwm;
        channel.speed_mode = kMode;
        channel.channel = side.channel;
        channel.timer_sel = kTimer;
        channel.duty = 0;
        result = ledc_channel_config(&channel);
        if (result == ESP_OK) result = gpio_input_enable(side.pwm);
        if (result != ESP_OK) {
            Fail("LEDC channel initialization", result);
            return false;
        }
    }
    pwm_ready_ = true;
    if (xTaskCreate(Run, "walle_motor", 3072, this, 5, &worker_) != pdPASS) {
        Fail("motor task creation", ESP_ERR_NO_MEM);
        return false;
    }
    return true;
}

void MotorController::Run(void* context) {
    auto& self = *static_cast<MotorController*>(context);
    for (;;) {
        {
            std::lock_guard guard(self.mutex_);
            self.Apply(NowMs());
        }
        ulTaskNotifyTake(pdTRUE, std::max<TickType_t>(1, pdMS_TO_TICKS(10)));
    }
}

void MotorController::Apply(int64_t now) {
    if (!pwm_ready_) return;
    if constexpr (kPoweredDrive) {
        ApplyPoweredDrive(now);
        return;
    }
    if (gpio_get_level(kMotorStandby) != 0) {
        Fail("STBY readback high", ESP_ERR_INVALID_STATE);
        return;
    }
    policy_.Tick(now);
    const auto status = policy_.GetStatus();

    if (status.generation != applied_generation_ || status.direction != applied_direction_) {
        auto result = gpio_set_level(kMotorStandby, 0);
        if (result == ESP_OK) result = ledc_stop(kMode, kLeft.channel, 0);
        if (result == ESP_OK) result = ledc_stop(kMode, kRight.channel, 0);
        if (result == ESP_OK) {
            // The low-speed channel update may take effect at a PWM boundary.
            esp_rom_delay_us(kPwmStopSettleUs);
            if (gpio_get_level(kLeft.pwm) || gpio_get_level(kRight.pwm)) {
                result = ESP_ERR_INVALID_STATE;
            }
        }
        if (result == ESP_OK) result = SetDirection(kLeft, LeftDirection(status.direction));
        if (result == ESP_OK) result = SetDirection(kRight, RightDirection(status.direction));
        if (result != ESP_OK) {
            Fail("motor stop/direction update", result);
            return;
        }
        // Do not re-apply PWM in the same iteration as changing direction.
        reverse_after_us_ = esp_timer_get_time() + kReversePauseUs;
        ramp_after_ms_ = 0;
        applied_speed_ = 0;
        applied_direction_ = status.direction;
        applied_generation_ = status.generation;
        ESP_LOGI(kTag, "mode=%d direction=%d; STBY=%d (test only)",
                 static_cast<int>(status.mode), static_cast<int>(status.direction),
                 gpio_get_level(kMotorStandby));
        return;
    }

    if (status.direction == D::Stop || esp_timer_get_time() < reverse_after_us_) return;
    if (status.speed == applied_speed_ || now < ramp_after_ms_) return;
    const auto next_speed = std::min(status.speed, applied_speed_ + kRampStep);
    auto result = SetDuty(kLeft, LeftDirection(status.direction) ? next_speed : 0);
    if (result == ESP_OK) result = SetDuty(kRight, RightDirection(status.direction) ? next_speed : 0);
    if (result != ESP_OK) {
        Fail("PWM update", result);
        return;
    }
    applied_speed_ = next_speed;
    ramp_after_ms_ = now + kRampIntervalMs;
}

void MotorController::StopPoweredDrive() {
    if (!pwm_ready_) return;
    const bool was_enabled = drive_enabled_;
    const unsigned last_speed = applied_speed_;
    const auto standby = gpio_set_level(kMotorStandby, 0);
    if (drive_enabled_) reverse_after_us_ = esp_timer_get_time() + kReversePauseUs;
    const auto left = ledc_stop(kMode, kLeft.channel, 0);
    const auto right = ledc_stop(kMode, kRight.channel, 0);
    const auto left_direction = SetDirection(kLeft, 0);
    const auto right_direction = SetDirection(kRight, 0);
    drive_enabled_ = false;
    applied_speed_ = 0;
    applied_direction_ = D::Stop;
    if (standby != ESP_OK || left != ESP_OK || right != ESP_OK ||
        left_direction != ESP_OK || right_direction != ESP_OK || gpio_get_level(kMotorStandby)) {
        Fail("powered drive shutdown", ESP_ERR_INVALID_STATE);
        return;
    }
    if (kFourWheelDrive && was_enabled) {
        ESP_LOGI(kTag, "drive trace: gen=%lu stopped STBY=%d last_pwm=%u",
                 static_cast<unsigned long>(applied_generation_), gpio_get_level(kMotorStandby), last_speed);
    }
}

void MotorController::ApplyPoweredDrive(int64_t now) {
    policy_.Tick(now);
    const auto status = policy_.GetStatus();
    if (!IsPoweredMotion(status.mode)) {
        if (drive_enabled_) StopPoweredDrive();
        if (gpio_get_level(kMotorStandby) || (kLeftPairTest && gpio_get_level(kRight.pwm))) {
            Fail("powered drive idle readback", ESP_ERR_INVALID_STATE);
        }
        return;
    }
    if (!gpio_get_level(kFunctionButton)) {
        s2_stopped_before_debounce_ = true;
        policy_.EmergencyStop();
        StopPoweredDrive();
        return;
    }
    if (gpio_get_level(kMotorStandby) != drive_enabled_ || (kLeftPairTest && gpio_get_level(kRight.pwm))) {
        Fail("powered drive active readback", ESP_ERR_INVALID_STATE);
        return;
    }
    const int left_direction = LeftDirection(status.direction);
    const int right_direction = kLeftPairTest ? 0 : RightDirection(status.direction);
    if (!drive_enabled_) {
        if (kFourWheelDrive && esp_timer_get_time() < reverse_after_us_) return;
        StopPoweredDrive();
        if (!pwm_ready_) return;
        esp_rom_delay_us(kPwmStopSettleUs);
        if (gpio_get_level(kLeft.pwm) || gpio_get_level(kRight.pwm) ||
            SetDirection(kLeft, left_direction) != ESP_OK ||
            SetDirection(kRight, right_direction) != ESP_OK) {
            Fail("powered drive preparation", ESP_ERR_INVALID_STATE);
            return;
        }
        now = NowMs();
        policy_.Tick(now);
        if (!IsPoweredMotion(policy_.GetStatus().mode)) {
            StopPoweredDrive();
            return;
        }
        if (!gpio_get_level(kFunctionButton)) {
            s2_stopped_before_debounce_ = true;
            policy_.EmergencyStop();
            StopPoweredDrive();
            return;
        }
        if (gpio_set_level(kMotorStandby, 1) != ESP_OK || !gpio_get_level(kMotorStandby)) {
            Fail("powered drive enable", ESP_ERR_INVALID_STATE);
            return;
        }
        drive_enabled_ = true;
        applied_generation_ = status.generation;
        applied_direction_ = status.direction;
        ramp_after_ms_ = now;
    }
    if (now < ramp_after_ms_ || applied_speed_ == status.speed) return;
    const auto step = policy_.IsFourDrivePulse() && status.speed > MotorPolicy::kLeftPairMaxSpeed
        ? kHighPulseRampStep : kRampStep;
    const auto next_speed = policy_.NextPoweredDuty(applied_speed_, step, kDirectPulseTest);
    auto result = SetDuty(kLeft, left_direction ? next_speed : 0);
    if (result == ESP_OK && kFourWheelDrive) result = SetDuty(kRight, right_direction ? next_speed : 0);
    if (result != ESP_OK) {
        Fail("powered drive PWM", result);
        return;
    }
    if (kFourWheelDrive && applied_speed_ == 0 && next_speed != 0) {
        ESP_LOGI(kTag, "drive trace: gen=%lu STBY=%d left_dir=%d left_pwm=%u right_dir=%d right_pwm=%u",
                 static_cast<unsigned long>(applied_generation_), gpio_get_level(kMotorStandby),
                 left_direction, left_direction ? next_speed : 0,
                 right_direction, right_direction ? next_speed : 0);
    }
    applied_speed_ = next_speed;
    ramp_after_ms_ = now + kRampIntervalMs;
}

void MotorController::Wake() {
    if (worker_) xTaskNotifyGive(worker_);
}

void MotorController::NetworkReady(bool ready) {
    std::lock_guard guard(mutex_);
    // Wi-Fi supplies hardware RNG entropy once the station is connected.
    if (ready && policy_.GetStatus().boot_id[0] == '\0') policy_.SetBootId(MakeBootId());
    policy_.Network(ready);
    if constexpr (kPoweredDrive) {
        if (!ready) StopPoweredDrive();
    }
    Wake();
}

bool MotorController::Arm() {
    std::lock_guard guard(mutex_);
    const auto armed = pwm_ready_ && policy_.Arm();
    Wake();
    return armed;
}

bool MotorController::ArmFromWeb(uint32_t generation, uint32_t stamp) {
    std::lock_guard guard(mutex_);
    return kFourWheelDrive && pwm_ready_ && gpio_get_level(kFunctionButton) &&
           generation == policy_.GetStatus().generation &&
           FreshMotorRequest(stamp, static_cast<uint32_t>(NowMs())) && policy_.Arm();
}

void MotorController::Disarm() {
    std::lock_guard guard(mutex_);
    policy_.Disarm();
    if constexpr (kPoweredDrive) StopPoweredDrive();
    Wake();
}

void MotorController::Stop() {
    std::lock_guard guard(mutex_);
    policy_.Stop();
    if constexpr (kPoweredDrive) StopPoweredDrive();
    Wake();
}

void MotorController::EmergencyStop() {
    std::lock_guard guard(mutex_);
    policy_.EmergencyStop();
    if constexpr (kPoweredDrive) StopPoweredDrive();
    Wake();
}

bool MotorController::StopOnS2Press() {
    std::lock_guard guard(mutex_);
    if (s2_stopped_before_debounce_) {
        s2_stopped_before_debounce_ = false;
        return true;
    }
    const auto mode = policy_.GetStatus().mode;
    if (mode != MotorMode::Idle && !IsPoweredMotion(mode)) return false;
    policy_.EmergencyStop();
    StopPoweredDrive();
    Wake();
    return true;
}

bool MotorController::ClearEmergency() {
    std::lock_guard guard(mutex_);
    const auto cleared = policy_.ClearEmergency();
    Wake();
    return cleared;
}

void MotorController::RecognizedSpeech(std::string_view text, uint32_t generation) {
    text = StripPunctuation(text);
    if (text == "紧急停止") { EmergencyStop(); return; }
    if (generation == 0 && text != "停止") {
        if (text == "前进" || text == "后退" || text == "左转" || text == "右转") {
            ESP_LOGI(kTag, "STT movement discarded: no recent armed microphone capture");
        }
        return;
    }
    LocalSpeechCommand(text, generation);
}

void MotorController::LocalSpeechCommand(std::string_view text, uint32_t generation) {
    if (text == "停止") { Stop(); return; }
    D direction = D::Stop;
    if (text == "前进") direction = D::Forward;
    if (text == "后退") direction = D::Backward;
    if (text == "左转") direction = D::Left;
    if (text == "右转") direction = D::Right;
    if (direction == D::Stop) return;
    std::lock_guard guard(mutex_);
    const bool accepted = kFourWheelDrive && pwm_ready_ && gpio_get_level(kFunctionButton) &&
                          policy_.Voice(direction, NowMs(), generation);
    const auto status = policy_.GetStatus();
    ESP_LOGI(kTag, "Local voice direction=%d accepted=%d motor_mode=%d network=%d generation=%lu/%lu pwm=%d",
             static_cast<int>(direction), accepted, static_cast<int>(status.mode), status.network_ready,
             static_cast<unsigned long>(generation), static_cast<unsigned long>(status.generation), pwm_ready_);
    if (accepted) Wake();
}

bool MotorController::PhoneStart(uint32_t session, D direction, unsigned speed,
                                 uint32_t generation, uint32_t stamp, bool pulse) {
    std::lock_guard guard(mutex_);
    const auto now = NowMs();
    const auto accepted = pwm_ready_ && (!kPoweredDrive || gpio_get_level(kFunctionButton)) &&
                          FreshMotorRequest(stamp, static_cast<uint32_t>(now)) &&
                          policy_.PhoneStart(session, direction, speed, generation, now, pulse);
    if constexpr (kPoweredDrive) {
        if (drive_enabled_ && !IsPoweredMotion(policy_.GetStatus().mode)) StopPoweredDrive();
    }
    Wake();
    return accepted;
}

bool MotorController::PhoneHeartbeat(uint32_t session, uint32_t sequence, unsigned speed,
                                     uint32_t stamp, int64_t& accepted_ms) {
    std::lock_guard guard(mutex_);
    const auto now = NowMs();
    const auto accepted = pwm_ready_ && FreshMotorRequest(stamp, static_cast<uint32_t>(now)) &&
                          policy_.PhoneHeartbeat(session, sequence, speed, now);
    if constexpr (kPoweredDrive) {
        if (drive_enabled_ && !IsPoweredMotion(policy_.GetStatus().mode)) StopPoweredDrive();
    }
    if (accepted) accepted_ms = now;
    Wake();
    return accepted;
}

void MotorController::PhoneRelease(uint32_t session) {
    std::lock_guard guard(mutex_);
    if (kFourWheelDrive && policy_.GetStatus().mode == MotorMode::Phone && !drive_enabled_) {
        ESP_LOGI(kTag, "drive trace: release received before drive gate enabled");
    }
    policy_.PhoneRelease(session);
    if constexpr (kPoweredDrive) {
        if (!IsPoweredMotion(policy_.GetStatus().mode)) StopPoweredDrive();
    }
    Wake();
}

MotorStatus MotorController::GetStatus() {
    std::lock_guard guard(mutex_);
    policy_.Tick(NowMs());
    if constexpr (kPoweredDrive) {
        if (drive_enabled_ && !IsPoweredMotion(policy_.GetStatus().mode)) StopPoweredDrive();
    }
    Wake();
    auto status = policy_.GetStatus();
    status.speed = applied_generation_ == status.generation &&
                           applied_direction_ == status.direction ? applied_speed_ : 0;
    return status;
}
