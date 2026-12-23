#include "wall_e_audio_codec.h"
#include "config.h"

#include <algorithm>
#include <array>
#include <esp_check.h>
#include <esp_log.h>

namespace {
constexpr const char* kTag = "WallEAudio";
// Populate the disabled TX DMA ring with silence before each start.
constexpr std::array<int32_t, AUDIO_CODEC_DMA_DESC_NUM * AUDIO_CODEC_DMA_FRAME_NUM> kSilence{};
}  // namespace

void WallEAudioCodec::InitializeAmplifierMute() {
    ESP_ERROR_CHECK(gpio_set_level(AUDIO_AMP_SD_PIN, 0));
    gpio_config_t cfg = {};
    cfg.pin_bit_mask = 1ULL << AUDIO_AMP_SD_PIN;
    cfg.mode = GPIO_MODE_OUTPUT;
    cfg.pull_up_en = GPIO_PULLUP_DISABLE;
    cfg.pull_down_en = GPIO_PULLDOWN_DISABLE;
    cfg.intr_type = GPIO_INTR_DISABLE;
    ESP_ERROR_CHECK(gpio_config(&cfg));
}

WallEAudioCodec::WallEAudioCodec()
    : NoAudioCodecSimplex(AUDIO_INPUT_SAMPLE_RATE, AUDIO_OUTPUT_SAMPLE_RATE,
                         AUDIO_I2S_SPK_GPIO_BCLK, AUDIO_I2S_SPK_GPIO_LRCK,
                         AUDIO_I2S_SPK_GPIO_DOUT, AUDIO_SPK_SLOT_MASK,
                         AUDIO_I2S_MIC_GPIO_SCK, AUDIO_I2S_MIC_GPIO_WS,
                         AUDIO_I2S_MIC_GPIO_DIN, AUDIO_MIC_SLOT_MASK) {
    InitializeAmplifierMute();
    ESP_LOGI(kTag, "RX I2S1: 16kHz/32-bit left; TX I2S0: 48kHz/32-bit left; SD=18");
}

void WallEAudioCodec::UpdateAmplifierGate() {
    ESP_ERROR_CHECK(gpio_set_level(AUDIO_AMP_SD_PIN,
                                  output_enabled_ && output_volume_ > 0 ? 1 : 0));
}

void WallEAudioCodec::EnableOutput(bool enable) {
    std::lock_guard<std::mutex> lock(output_control_mutex_);
    if (enable == output_enabled_) {
        UpdateAmplifierGate();
        return;
    }
    // Keep the amp shut down while the I2S clock state changes.
    ESP_ERROR_CHECK(gpio_set_level(AUDIO_AMP_SD_PIN, 0));
    if (enable) {
        size_t loaded = 0;
        ESP_ERROR_CHECK(i2s_channel_preload_data(tx_handle_, kSilence.data(),
                                                sizeof(kSilence), &loaded));
        ESP_ERROR_CHECK(loaded > 0 ? ESP_OK : ESP_ERR_INVALID_STATE);
    }
    NoAudioCodec::EnableOutput(enable);
    UpdateAmplifierGate();
}

void WallEAudioCodec::SetOutputVolume(int volume) {
    std::lock_guard<std::mutex> lock(output_control_mutex_);
    volume = std::clamp(volume, 0, 100);
    // Hardware mute precedes changing the software volume to zero.
    if (volume == 0) {
        ESP_ERROR_CHECK(gpio_set_level(AUDIO_AMP_SD_PIN, 0));
    }
    {
        // NoAudioCodec::Write reads output_volume_ while holding this mutex.
        std::lock_guard<std::mutex> io_lock(data_if_mutex_);
        AudioCodec::SetOutputVolume(volume);
    }
    UpdateAmplifierGate();
}
