#include "../../main/boards/wall-e-s3/motor_policy.h"

constexpr bool OneShot() {
    using D = MotorDirection;
    MotorPolicy motor(true);
    motor.Network(true);
    if (motor.PhoneStart(1, D::Forward, 30, motor.GetStatus().generation, 10)) return false;
    if (!motor.Arm()) return false;
    const auto generation = motor.GetStatus().generation;
    if (motor.PhoneStart(1, D::Left, 30, generation, 10) ||
        motor.PhoneStart(1, D::Forward, 0, generation, 10) ||
        motor.Voice(D::Forward, 10, generation)) return false;
    if (!motor.PhoneStart(1, D::Forward, 30, generation, 10) ||
        !motor.GetStatus().left_pair_test || motor.GetStatus().test_mode ||
        motor.GetStatus().speed != 12) return false;
    if (!motor.PhoneHeartbeat(1, 1, 30, 150) || motor.GetStatus().speed != 12) return false;
    motor.Tick(209);
    if (motor.GetStatus().mode != MotorMode::Phone) return false;
    motor.Tick(210);
    return motor.GetStatus().mode == MotorMode::Disarmed &&
           motor.GetStatus().speed == 0 &&
           !motor.PhoneHeartbeat(1, 2, 10, 211) &&
           !motor.PhoneStart(2, D::Forward, 10, generation, 211);
}

constexpr bool StopsConsumeAuthorization() {
    using D = MotorDirection;
    MotorPolicy motor(true);
    motor.Network(true);
    if (!motor.Arm() || !motor.PhoneStart(1, D::Forward, 10, motor.GetStatus().generation, 10)) return false;
    motor.PhoneRelease(2);
    if (motor.GetStatus().mode != MotorMode::Phone) return false;
    motor.PhoneRelease(1);
    if (motor.GetStatus().mode != MotorMode::Disarmed || !motor.Arm()) return false;
    if (!motor.PhoneStart(2, D::Forward, 10, motor.GetStatus().generation, 20)) return false;
    motor.Network(false);
    motor.Network(true);
    if (motor.GetStatus().mode != MotorMode::Disarmed || !motor.Arm()) return false;
    motor.EmergencyStop();
    motor.Stop();
    if (motor.GetStatus().mode != MotorMode::Emergency || motor.Arm()) return false;
    if (!motor.ClearEmergency() || motor.GetStatus().mode != MotorMode::Disarmed) return false;
    motor.Fail();
    return !motor.ClearEmergency() && !motor.Arm() && motor.GetStatus().mode == MotorMode::Fault;
}

static_assert(OneShot());
static_assert(StopsConsumeAuthorization());
static_assert(MotorPolicy::kPhoneTimeoutMs == 600);
static_assert(MotorPolicy::kMaxSpeed == 30);
