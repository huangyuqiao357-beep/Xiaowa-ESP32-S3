#include "../../main/boards/wall-e-s3/motor_policy.h"

#include <cassert>

constexpr bool CheckMotorPolicy() {
    using D = MotorDirection;
    using M = MotorMode;
    MotorPolicy motor;
    assert(motor.GetStatus().mode == M::Disarmed);
    assert(!motor.Arm());
    motor.Network(true);
    assert(motor.Arm());
    assert(motor.Voice(D::Forward, 0, motor.GetStatus().generation));
    assert(motor.GetStatus().mode == M::Voice);
    motor.Tick(999);
    assert(motor.GetStatus().direction == D::Forward);
    motor.Tick(1000);
    assert(motor.GetStatus().mode == M::Idle);
    assert(motor.GetStatus().speed == 0);
    assert(motor.Voice(D::Backward, 1001, motor.GetStatus().generation));
    assert(motor.PhoneStart(7, D::Left, 99, motor.GetStatus().generation, 1100));
    assert(motor.GetStatus().speed == 30);
    assert(!motor.Voice(D::Forward, 1101, motor.GetStatus().generation));
    assert(!motor.PhoneStart(8, D::Right, 20, motor.GetStatus().generation, 1101));
    assert(!motor.PhoneHeartbeat(8, 1, 15, 1200));
    assert(motor.PhoneHeartbeat(7, 1, 15, 1300));
    assert(!motor.PhoneHeartbeat(7, 1, 30, 1499));
    motor.Tick(1899);
    assert(motor.GetStatus().mode == M::Phone);
    assert(!motor.PhoneHeartbeat(7, 2, 15, 1900));
    assert(motor.GetStatus().mode == M::Idle);
    assert(!motor.PhoneStart(7, D::Left, 20, motor.GetStatus().generation, 1901));
    motor.PhoneRelease(9);
    assert(!motor.PhoneStart(9, D::Left, 20, motor.GetStatus().generation, 1902));
    assert(motor.PhoneStart(10, D::Right, 20, motor.GetStatus().generation, 1903));
    const auto stopped_generation = motor.GetStatus().generation;
    motor.Stop();
    assert(!motor.PhoneStart(11, D::Right, 20, stopped_generation, 1904));
    assert(!motor.PhoneHeartbeat(10, 1, 20, 1904));
    assert(!motor.PhoneStart(10, D::Right, 20, motor.GetStatus().generation, 1904));
    assert(motor.Voice(D::Forward, 1905, motor.GetStatus().generation));
    motor.EmergencyStop();
    motor.Stop();
    assert(motor.GetStatus().mode == M::Emergency);
    assert(!motor.Arm() && !motor.Voice(D::Forward, 1906, motor.GetStatus().generation));
    assert(motor.ClearEmergency());
    assert(motor.GetStatus().mode == M::Disarmed);
    assert(motor.Arm());
    assert(motor.Voice(D::Forward, 2000, motor.GetStatus().generation));
    motor.Network(false);
    motor.Network(true);
    assert(motor.GetStatus().mode == M::Disarmed);
    assert(!motor.Voice(D::Forward, 2001, motor.GetStatus().generation));
    motor.Fail();
    assert(!motor.Arm() && !motor.ClearEmergency());
    assert(motor.GetStatus().mode == M::Fault);
    return true;
}

static_assert(CheckMotorPolicy());

constexpr bool CheckReleaseAndRearm() {
    using D = MotorDirection;
    using M = MotorMode;
    MotorPolicy motor;
    motor.Network(true);
    assert(motor.Arm());
    auto generation = motor.GetStatus().generation;
    assert(motor.PhoneStart(21, D::Forward, 30, generation, 10));
    motor.PhoneRelease(22);
    assert(motor.GetStatus().mode == M::Phone);
    assert(motor.PhoneHeartbeat(21, 1, 30, 210));
    motor.PhoneRelease(21);
    assert(motor.GetStatus().mode == M::Idle);
    assert(!motor.PhoneHeartbeat(21, 2, 30, 211));
    assert(!motor.PhoneStart(22, D::Forward, 30, generation, 212));

    generation = motor.GetStatus().generation;
    assert(motor.PhoneStart(23, D::Forward, 30, generation, 213));
    motor.EmergencyStop();
    motor.PhoneRelease(23);
    motor.Network(false);
    motor.Network(true);
    assert(motor.GetStatus().mode == M::Emergency);
    assert(!motor.PhoneHeartbeat(23, 1, 30, 214));
    assert(motor.ClearEmergency());
    assert(!motor.PhoneStart(24, D::Forward, 30, motor.GetStatus().generation, 215));
    assert(motor.Arm());
    assert(!motor.PhoneStart(24, D::Forward, 30, generation, 216));
    assert(motor.PhoneStart(25, D::Backward, 30, motor.GetStatus().generation, 217));
    motor.Disarm();
    assert(motor.GetStatus().mode == M::Disarmed);
    assert(motor.GetStatus().speed == 0);
    assert(!motor.PhoneHeartbeat(25, 1, 30, 218));
    return true;
}

static_assert(CheckReleaseAndRearm());

static_assert(!MatchesMotorBoot("0123456789abcdef0123456789abcdef",
                                "0123456789abcdef0123456789abcdee"));
static_assert(!MatchesMotorBoot("", ""));
static_assert(MatchesMotorBoot("0123456789abcdef0123456789abcdef",
                               "0123456789abcdef0123456789abcdef"));

constexpr bool CheckUnassociatedSpeech() {
    MotorPolicy motor;
    motor.Network(true);
    assert(motor.Arm());
    assert(!motor.Voice(MotorDirection::Forward, 0, 0));
    const auto earlier = motor.GetStatus().generation;
    motor.Stop();
    assert(!motor.Voice(MotorDirection::Forward, 1, earlier));
    motor.EmergencyStop();
    assert(motor.ClearEmergency());
    assert(motor.Arm());
    assert(!motor.Voice(MotorDirection::Forward, 2, earlier));
    return true;
}

static_assert(CheckUnassociatedSpeech());

constexpr bool CheckPoweredVoice() {
    using D = MotorDirection;
    using M = MotorMode;
    for (auto direction : {D::Forward, D::Backward, D::Left, D::Right}) {
        MotorPolicy motor(false, true);
        motor.Network(true);
        assert(!motor.Voice(direction, 1, motor.GetStatus().generation));
        assert(motor.Arm());
        auto generation = motor.GetStatus().generation;
        assert(motor.Voice(direction, 10, generation));
        assert(motor.GetStatus().mode == M::Voice);
        assert(motor.GetStatus().direction == direction);
        assert(motor.GetStatus().speed == MotorPolicy::kFourDriveVoiceSpeed);
        assert(!motor.PhoneStart(7, D::Forward, 60, generation, 11));
        assert(!motor.Voice(D::Right, 12, generation));
        motor.Tick(1009);
        assert(motor.GetStatus().mode == M::Voice);
        motor.Tick(1010);
        assert(motor.GetStatus().mode == M::Disarmed);
        assert(motor.GetStatus().speed == 0);
        assert(motor.Arm());
        assert(!motor.Voice(direction, 1011, generation));
        generation = motor.GetStatus().generation;
        assert(motor.PhoneStart(8, direction, 60, generation, 1012, false));
        assert(!motor.Voice(direction, 1013, generation));
        motor.Stop();
        assert(motor.GetStatus().mode == M::Idle);
        assert(motor.GetStatus().speed == 0);
        assert(motor.Voice(direction, 1014, motor.GetStatus().generation));
        motor.Disarm();
        assert(motor.GetStatus().mode == M::Disarmed);
        assert(motor.GetStatus().speed == 0);
    }
    return true;
}

static_assert(CheckPoweredVoice());
static_assert(MotorPolicy::kPhoneTimeoutMs == 600);
static_assert(FreshMotorRequest(250, 849));
static_assert(!FreshMotorRequest(250, 850));
static_assert(!FreshMotorRequest(0, 1));
static_assert(!FreshMotorRequest(300, 250));
static_assert(FreshMotorRequest(UINT32_MAX, 20));

int main() { return CheckMotorPolicy() && CheckReleaseAndRearm() ? 0 : 1; }
