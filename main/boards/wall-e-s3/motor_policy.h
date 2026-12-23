#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <string_view>

enum class MotorDirection { Stop, Forward, Backward, Left, Right };
enum class MotorMode { Disarmed, Idle, Voice, Phone, Emergency, Fault };

struct MotorStatus {
    MotorMode mode = MotorMode::Disarmed;
    MotorDirection direction = MotorDirection::Stop;
    unsigned speed = 0;
    bool test_mode = true;
    bool left_pair_test = false;
    bool four_wheel_drive = false;
    bool network_ready = false;
    uint32_t generation = 1;
    std::array<char, 33> boot_id{};
};

constexpr bool MatchesMotorBoot(std::string_view current, std::string_view request) {
    return current.size() == 32 && request == current;
}

class MotorPolicy {
public:
    static constexpr unsigned kMaxSpeed = 30;
    static constexpr int64_t kPhoneTimeoutMs = 600;
    static constexpr int64_t kVoiceDurationMs = 1000;
    static constexpr int64_t kLeftPairDurationMs = 200;
    static constexpr unsigned kLeftPairMaxSpeed = 12;
    static constexpr unsigned kFourDrivePulseMaxSpeed = 80;
    static constexpr unsigned kFourDriveHoldMaxSpeed = 80;
    static constexpr unsigned kFourDriveVoiceSpeed = 60;
    static_assert(kLeftPairMaxSpeed <= kMaxSpeed);

    constexpr explicit MotorPolicy(bool left_pair = false, bool four_wheel = false) {
        status_.test_mode = !left_pair && !four_wheel;
        status_.left_pair_test = left_pair;
        status_.four_wheel_drive = four_wheel;
    }

    constexpr MotorStatus GetStatus() const { return status_; }
    constexpr bool IsFourDrivePulse() const { return status_.four_wheel_drive && pulse_deadline_ != 0; }

    constexpr unsigned NextPoweredDuty(unsigned applied, unsigned ramp_step, bool direct_pulse) const {
        if (direct_pulse && IsFourDrivePulse()) return status_.speed;
        return std::min(status_.speed, applied + ramp_step);
    }

    constexpr bool Arm() {
        if (!status_.network_ready || status_.mode != MotorMode::Disarmed) return false;
        ChangeMode(MotorMode::Idle);
        return true;
    }

    constexpr void Disarm() {
        ChangeMode(IsLocked() ? status_.mode : MotorMode::Disarmed);
    }

    constexpr void Network(bool ready) {
        if (status_.network_ready == ready) return;
        status_.network_ready = ready;
        if (!ready) Disarm();
    }

    void SetBootId(const std::array<char, 33>& id) { status_.boot_id = id; }

    constexpr void Stop() {
        if (status_.left_pair_test) {
            Disarm();
            return;
        }
        ChangeMode(status_.mode == MotorMode::Voice || status_.mode == MotorMode::Phone
                       ? MotorMode::Idle : status_.mode);
    }

    constexpr void EmergencyStop() {
        ChangeMode(status_.mode == MotorMode::Fault ? MotorMode::Fault : MotorMode::Emergency);
    }

    constexpr bool ClearEmergency() {
        if (status_.mode != MotorMode::Emergency) return false;
        ChangeMode(MotorMode::Disarmed);
        return true;
    }

    constexpr void Fail() { ChangeMode(MotorMode::Fault); }

    constexpr bool Voice(MotorDirection direction, int64_t now, uint32_t recording_generation) {
        Tick(now);
        if ((!status_.test_mode && !status_.four_wheel_drive) || !recording_generation ||
            recording_generation != status_.generation ||
            !IsMotion(direction) || !status_.network_ready ||
            (status_.mode != MotorMode::Idle &&
             (status_.four_wheel_drive || status_.mode != MotorMode::Voice))) return false;
        Begin(MotorMode::Voice, direction, status_.four_wheel_drive ? kFourDriveVoiceSpeed : kMaxSpeed,
              now + kVoiceDurationMs);
        return true;
    }

    constexpr bool PhoneStart(uint32_t session, MotorDirection direction, unsigned speed,
                    uint32_t generation, int64_t now, bool pulse = true) {
        Tick(now);
        if (status_.left_pair_test &&
            (direction != MotorDirection::Forward || !speed || status_.mode != MotorMode::Idle)) return false;
        if (status_.four_wheel_drive && (!speed || status_.mode != MotorMode::Idle)) return false;
        if (!session || generation != status_.generation || !IsMotion(direction) ||
            !status_.network_ready ||
            (status_.mode != MotorMode::Idle && status_.mode != MotorMode::Voice) ||
            std::find(cancelled_.begin(), cancelled_.end(), session) != cancelled_.end()) return false;
        phone_session_ = session;
        phone_sequence_ = 0;
        const unsigned limit = status_.four_wheel_drive
            ? (pulse ? kFourDrivePulseMaxSpeed : kFourDriveHoldMaxSpeed)
            : (status_.test_mode ? kMaxSpeed : kLeftPairMaxSpeed);
        speed = std::min(speed, limit);
        pulse_deadline_ = (status_.left_pair_test || (status_.four_wheel_drive && pulse))
            ? now + kLeftPairDurationMs : 0;
        Begin(MotorMode::Phone, direction, speed, now + kPhoneTimeoutMs);
        return true;
    }

    constexpr bool PhoneHeartbeat(uint32_t session, uint32_t sequence, unsigned speed, int64_t now) {
        Tick(now);
        if (status_.mode != MotorMode::Phone || (status_.four_wheel_drive && pulse_deadline_) ||
            phone_session_ != session ||
            sequence <= phone_sequence_) return false;
        phone_sequence_ = sequence;
        if (!status_.left_pair_test) {
            status_.speed = std::min(speed, status_.four_wheel_drive ? kFourDriveHoldMaxSpeed : kMaxSpeed);
        }
        deadline_ = now + kPhoneTimeoutMs;
        return true;
    }

    constexpr void PhoneRelease(uint32_t session) {
        if (!session) return;
        if (status_.mode == MotorMode::Phone && phone_session_ == session) {
            Stop();
        } else if (status_.mode != MotorMode::Phone) {
            // A release can arrive before the corresponding HTTP start.
            RememberCancelled(session);
            BumpGeneration();
        }
    }

    constexpr void Tick(int64_t now) {
        if (status_.mode != MotorMode::Voice && status_.mode != MotorMode::Phone) return;
        if (pulse_deadline_ && now >= pulse_deadline_) {
            Stop();
        } else if (now >= deadline_) {
            if (status_.four_wheel_drive) Disarm();
            else Stop();
        }
    }

private:
    static constexpr bool IsMotion(MotorDirection direction) {
        return direction == MotorDirection::Forward || direction == MotorDirection::Backward ||
               direction == MotorDirection::Left || direction == MotorDirection::Right;
    }

    constexpr bool IsLocked() const {
        return status_.mode == MotorMode::Emergency || status_.mode == MotorMode::Fault;
    }

    constexpr void RememberCancelled(uint32_t session) {
        cancelled_[cancelled_index_] = session;
        cancelled_index_ = (cancelled_index_ + 1) % cancelled_.size();
    }

    constexpr void BumpGeneration() {
        ++status_.generation;
        if (!status_.generation) ++status_.generation;
    }

    constexpr void ChangeMode(MotorMode mode) {
        if (phone_session_) RememberCancelled(phone_session_);
        phone_session_ = 0;
        deadline_ = 0;
        pulse_deadline_ = 0;
        BumpGeneration();
        Begin(mode, MotorDirection::Stop, 0, 0);
    }

    constexpr void Begin(MotorMode mode, MotorDirection direction, unsigned speed, int64_t deadline) {
        status_.mode = mode;
        status_.direction = direction;
        status_.speed = speed;
        deadline_ = deadline;
    }

    MotorStatus status_;
    int64_t deadline_ = 0;
    int64_t pulse_deadline_ = 0;
    uint32_t phone_session_ = 0;
    uint32_t phone_sequence_ = 0;
    std::array<uint32_t, 16> cancelled_{};
    unsigned cancelled_index_ = 0;
};

constexpr bool FreshMotorRequest(uint32_t stamp, uint32_t now) {
    return stamp && static_cast<uint32_t>(now - stamp) < MotorPolicy::kPhoneTimeoutMs;
}
