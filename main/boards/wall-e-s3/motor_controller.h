#pragma once

#include "motor_policy.h"

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <mutex>
#include <string_view>

#ifdef LEFT_PAIR_TEST
inline constexpr bool kLeftPairTest = true;
#else
inline constexpr bool kLeftPairTest = false;
#endif

#ifdef FOUR_WHEEL_DRIVE
inline constexpr bool kFourWheelDrive = true;
#else
inline constexpr bool kFourWheelDrive = false;
#endif
inline constexpr bool kPoweredDrive = kLeftPairTest || kFourWheelDrive;

class MotorController {
public:
    static MotorController& Instance();

    void PrepareBoot();
    bool Init();
    void NetworkReady(bool ready);
    bool Arm();
    bool ArmFromWeb(uint32_t generation, uint32_t stamp);
    void Disarm();
    void Stop();
    void EmergencyStop();
    bool ClearEmergency();
    bool StopOnS2Press();
    void RecognizedSpeech(std::string_view text, uint32_t generation);
    void LocalSpeechCommand(std::string_view text, uint32_t generation);
    bool PhoneStart(uint32_t session, MotorDirection direction, unsigned speed,
                    uint32_t generation, uint32_t stamp, bool pulse = true);
    bool PhoneHeartbeat(uint32_t session, uint32_t sequence, unsigned speed,
                        uint32_t stamp, int64_t& accepted_ms);
    void PhoneRelease(uint32_t session);
    MotorStatus GetStatus();

private:
    MotorController() = default;
    static void Run(void* context);
    void Apply(int64_t now);
    void ApplyPoweredDrive(int64_t now);
    void StopPoweredDrive();
    void Fail(const char* operation, int error);
    void Wake();

    std::mutex mutex_;
    MotorPolicy policy_{kLeftPairTest, kFourWheelDrive};
    TaskHandle_t worker_ = nullptr;
    bool boot_prepared_ = false;
    bool init_attempted_ = false;
    bool pwm_ready_ = false;
    bool drive_enabled_ = false;
    bool s2_stopped_before_debounce_ = false;
    MotorDirection applied_direction_ = MotorDirection::Stop;
    uint32_t applied_generation_ = 0;
    unsigned applied_speed_ = 0;
    int64_t reverse_after_us_ = 0;
    int64_t ramp_after_ms_ = 0;
};
