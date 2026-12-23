#pragma once

#include <array>
#include <driver/gpio.h>
#include <driver/i2s_std.h>

#define AUDIO_INPUT_SAMPLE_RATE 16000
#define AUDIO_OUTPUT_SAMPLE_RATE 48000

#define AUDIO_I2S_MIC_GPIO_SCK GPIO_NUM_15
#define AUDIO_I2S_MIC_GPIO_WS GPIO_NUM_16
#define AUDIO_I2S_MIC_GPIO_DIN GPIO_NUM_17
#define AUDIO_I2S_SPK_GPIO_BCLK GPIO_NUM_4
#define AUDIO_I2S_SPK_GPIO_LRCK GPIO_NUM_5
#define AUDIO_I2S_SPK_GPIO_DOUT GPIO_NUM_6
#define AUDIO_AMP_SD_PIN GPIO_NUM_18

// Generic upstream 32-bit Philips I2S input. Confirm the actual microphone later.
#define AUDIO_MIC_SLOT_MASK I2S_STD_SLOT_LEFT
#define AUDIO_SPK_SLOT_MASK I2S_STD_SLOT_LEFT

#define DISPLAY_CS_PIN GPIO_NUM_10
#define DISPLAY_DC_PIN GPIO_NUM_9
#define DISPLAY_RST_PIN GPIO_NUM_8
#define DISPLAY_MOSI_PIN GPIO_NUM_11
#define DISPLAY_CLK_PIN GPIO_NUM_12
// Unknown physical BL wiring: no GPIO/PWM ownership.
#define DISPLAY_BACKLIGHT_PIN GPIO_NUM_NC
#define DISPLAY_WIDTH 240
#define DISPLAY_HEIGHT 240

// Initial ST7789 module parameters, pending physical color/offset verification.
#define DISPLAY_SPI_MODE 0
#define DISPLAY_SPI_CLOCK_HZ (20 * 1000 * 1000)
#define DISPLAY_RGB_ORDER LCD_RGB_ELEMENT_ORDER_RGB
#define DISPLAY_INVERT_COLOR true
#define DISPLAY_MIRROR_X false
#define DISPLAY_MIRROR_Y false
#define DISPLAY_SWAP_XY false
#define DISPLAY_OFFSET_X 0
#define DISPLAY_OFFSET_Y 0

namespace WallEHardware {
constexpr std::array<gpio_num_t, 12> kPins = {
    DISPLAY_CS_PIN, DISPLAY_DC_PIN, DISPLAY_RST_PIN, DISPLAY_MOSI_PIN, DISPLAY_CLK_PIN,
    AUDIO_I2S_MIC_GPIO_SCK, AUDIO_I2S_MIC_GPIO_WS, AUDIO_I2S_MIC_GPIO_DIN,
    AUDIO_I2S_SPK_GPIO_BCLK, AUDIO_I2S_SPK_GPIO_LRCK, AUDIO_I2S_SPK_GPIO_DOUT, AUDIO_AMP_SD_PIN};
constexpr bool PinsAreUnique() {
    for (size_t i = 0; i < kPins.size(); ++i) {
        for (size_t j = i + 1; j < kPins.size(); ++j) {
            if (kPins[i] == kPins[j]) return false;
        }
    }
    return true;
}
static_assert(PinsAreUnique(), "WALL-E peripheral GPIOs must not overlap");
static_assert(DISPLAY_BACKLIGHT_PIN == GPIO_NUM_NC, "Backlight is supplied by the PCB");

namespace PcbV11 {
constexpr gpio_num_t kMotorStandby = GPIO_NUM_38;
constexpr gpio_num_t kLeftPwm = GPIO_NUM_1;
constexpr gpio_num_t kLeftIn1 = GPIO_NUM_47;
constexpr gpio_num_t kLeftIn2 = GPIO_NUM_7;
constexpr gpio_num_t kRightPwm = GPIO_NUM_13;
constexpr gpio_num_t kRightIn1 = GPIO_NUM_14;
constexpr gpio_num_t kRightIn2 = GPIO_NUM_21;
constexpr gpio_num_t kChatButton = GPIO_NUM_2;
constexpr gpio_num_t kFunctionButton = GPIO_NUM_40;
constexpr unsigned kSpiClockHz = 10'000'000;

constexpr std::array kMotorPins = {kMotorStandby, kLeftPwm, kLeftIn1, kLeftIn2,
                                   kRightPwm, kRightIn1, kRightIn2};
constexpr bool PinsMatchBoard() {
    uint64_t assigned = (1ULL << kChatButton) | (1ULL << kFunctionButton);
    for (auto pin : kPins) {
        const auto bit = 1ULL << pin;
        if (assigned & bit) return false;
        assigned |= bit;
    }
    for (auto pin : kMotorPins) {
        const auto bit = 1ULL << pin;
        if (assigned & bit) return false;
        assigned |= bit;
    }
    return kChatButton != kFunctionButton;
}
static_assert(PinsMatchBoard(), "PCB V1.1 peripheral GPIOs must not overlap");
}  // namespace PcbV11
}  // namespace WallEHardware
