#include "../../main/boards/wall-e-s3/motor_policy.h"

using D = MotorDirection;

constexpr bool ContinuousDrive() {
    MotorPolicy motor(false, true);
    motor.Network(true);
    if (motor.PhoneStart(1, D::Backward, 20, motor.GetStatus().generation, 0, false)) return false;
    if (!motor.Arm()) return false;
    const auto generation = motor.GetStatus().generation;
    if (!motor.PhoneStart(1, D::Backward, 20, generation, 10, false)) return false;
    if (motor.GetStatus().speed != 20 || motor.GetStatus().direction != D::Backward) return false;
    if (motor.PhoneStart(2, D::Forward, 10, generation, 50, false)) return false;
    if (!motor.PhoneHeartbeat(1, 1, 7, 250) || motor.GetStatus().speed != 7) return false;
    motor.Tick(849);
    if (motor.GetStatus().mode != MotorMode::Phone) return false;
    motor.Tick(850);
    return motor.GetStatus().mode == MotorMode::Disarmed && motor.GetStatus().speed == 0 &&
           !motor.PhoneHeartbeat(1, 2, 12, 851);
}

constexpr bool PulseAndRelease() {
    MotorPolicy motor(false, true);
    motor.Network(true);
    if (!motor.Arm() || !motor.PhoneStart(1, D::Right, 95, motor.GetStatus().generation, 10, true)) return false;
    if (motor.GetStatus().speed != 80 || !motor.IsFourDrivePulse()) return false;
    if (motor.PhoneHeartbeat(1, 1, 12, 100)) return false;
    motor.Tick(209);
    if (motor.GetStatus().mode != MotorMode::Phone) return false;
    motor.Tick(210);
    if (motor.GetStatus().mode != MotorMode::Idle ||
        !motor.PhoneStart(2, D::Left, 12, motor.GetStatus().generation, 300, false)) return false;
    motor.PhoneRelease(1);
    if (motor.GetStatus().mode != MotorMode::Phone) return false;
    motor.PhoneRelease(2);
    if (motor.GetStatus().mode != MotorMode::Idle ||
        !motor.PhoneStart(3, D::Forward, 12, motor.GetStatus().generation, 400, false)) return false;
    motor.EmergencyStop();
    return motor.GetStatus().mode == MotorMode::Emergency && motor.GetStatus().speed == 0 &&
           !motor.PhoneHeartbeat(3, 1, 12, 401);
}

static_assert(ContinuousDrive());
static_assert(PulseAndRelease());
