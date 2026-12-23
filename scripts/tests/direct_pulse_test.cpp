#include "../../main/boards/wall-e-s3/motor_policy.h"

using D = MotorDirection;

constexpr bool DirectPulseRetainsLimits() {
    MotorPolicy motor(false, true);
    motor.Network(true);
    if (motor.NextPoweredDuty(0, 8, true) != 0) return false;
    if (!motor.Arm() || !motor.PhoneStart(1, D::Left, 95, motor.GetStatus().generation, 10, true)) return false;
    if (motor.NextPoweredDuty(0, 8, true) != 80 || motor.NextPoweredDuty(0, 8, false) != 8) return false;
    if (motor.PhoneHeartbeat(1, 1, 80, 100)) return false;
    motor.Tick(209);
    if (motor.NextPoweredDuty(0, 8, true) != 80) return false;
    motor.Tick(210);
    if (motor.NextPoweredDuty(80, 8, true) != 0 || motor.GetStatus().mode != MotorMode::Disarmed) return false;

    if (!motor.Arm() || !motor.PhoneStart(2, D::Forward, 6, motor.GetStatus().generation, 300, true)) return false;
    if (motor.NextPoweredDuty(0, 8, true) != 6) return false;
    motor.PhoneRelease(2);
    if (motor.NextPoweredDuty(6, 8, true) != 0) return false;

    if (!motor.Arm() || !motor.PhoneStart(3, D::Backward, 80, motor.GetStatus().generation, 500, false)) return false;
    if (motor.NextPoweredDuty(0, 2, true) != 2 || motor.GetStatus().speed != 12) return false;
    motor.EmergencyStop();
    return motor.GetStatus().mode == MotorMode::Emergency && motor.NextPoweredDuty(2, 2, true) == 0;
}

static_assert(DirectPulseRetainsLimits());
