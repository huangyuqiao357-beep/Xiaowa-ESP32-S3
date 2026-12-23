#pragma once

#include "codecs/no_audio_codec.h"

#include <mutex>

class WallEAudioCodec : public NoAudioCodecSimplex {
public:
    static void InitializeAmplifierMute();
    WallEAudioCodec();
    void EnableOutput(bool enable) override;
    void SetOutputVolume(int volume) override;

private:
    // Separate from the upstream I/O mutex: never recursively lock that mutex.
    std::mutex output_control_mutex_;
    void UpdateAmplifierGate();
};
