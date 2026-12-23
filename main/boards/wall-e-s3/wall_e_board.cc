#include "wifi_board.h"
#include "config.h"
#include "wall_e_audio_codec.h"
#include "wall_e_nvs.h"
#include "wall_e_display.h"

#include <driver/spi_common.h>
#include <esp_lcd_panel_io.h>
#include <esp_lcd_panel_ops.h>
#include <esp_lcd_panel_vendor.h>
#include <esp_log.h>

#ifdef WALL_E_PCB_V11
#include "application.h"
#include "button.h"
#include "motor_controller.h"
#include "motor_http.h"

#include <algorithm>
#include <esp_attr.h>
#include <esp_lcd_panel_commands.h>
#include <esp_timer.h>
#include <mutex>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

namespace {
using namespace WallEHardware::PcbV11;
constexpr char kPcbTag[] = "WallEPcbV11";

void ShowPanelTest(esp_lcd_panel_io_handle_t io, esp_lcd_panel_handle_t panel) {
    // RGB565 in SPI byte order. Keep the buffer alive until all DMA transfers finish.
    constexpr int kRows = 8;
    constexpr uint16_t kColors[] = {0x00f8, 0xe007, 0x1f00};
    DMA_ATTR static uint16_t pixels[DISPLAY_WIDTH * kRows];
    ESP_ERROR_CHECK(esp_lcd_panel_set_gap(panel, DISPLAY_OFFSET_X, DISPLAY_OFFSET_Y));
    ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(panel, true));
    for (int y = 0; y < DISPLAY_HEIGHT; y += kRows) {
        const int band = y * 3 / DISPLAY_HEIGHT;
        if (y == 0 || (y - kRows) * 3 / DISPLAY_HEIGHT != band) {
            ESP_ERROR_CHECK(esp_lcd_panel_io_tx_param(io, LCD_CMD_NOP, nullptr, 0));
            std::fill_n(pixels, DISPLAY_WIDTH * kRows, kColors[band]);
        }
        ESP_ERROR_CHECK(esp_lcd_panel_draw_bitmap(panel, 0, y, DISPLAY_WIDTH,
                                                  std::min(y + kRows, DISPLAY_HEIGHT), pixels));
    }
    ESP_ERROR_CHECK(esp_lcd_panel_io_tx_param(io, LCD_CMD_NOP, nullptr, 0));
    ESP_LOGI(kPcbTag, "ST7789 test bands transmitted; handing off to LVGL");
    vTaskDelay(pdMS_TO_TICKS(1200));
}
}  // namespace
#endif

// Strong override of the common pre-construction initialization policy.
// Kept with create_board so the board object is always pulled into the link.
esp_err_t Board::InitializeNvs() {
#ifdef WALL_E_PCB_V11
    MotorController::Instance().PrepareBoot();
#endif
    return InitializeWallENvs();
}

class WallES3Board : public WifiBoard {
private:
    WallEDisplay* display_ = nullptr;

#ifdef WALL_E_PCB_V11
    Button chat_button_{kChatButton};
    Button function_button_{kFunctionButton, false, 2000};
    bool s2_stopped_on_press_ = false;
    std::mutex speech_capture_mutex_;
    uint32_t speech_capture_generation_ = 0;
    int64_t speech_capture_deadline_us_ = 0;
    void InitializeButtons() {
        chat_button_.OnClick([]() {
            ESP_LOGI(kPcbTag, "S1 chat button clicked");
            Application::GetInstance().ToggleChatState();
        });
        if constexpr (kPoweredDrive) {
            function_button_.OnPressDown([this]() {
                s2_stopped_on_press_ = MotorController::Instance().StopOnS2Press();
            });
        }
        function_button_.OnClick([]() {
            if constexpr (kFourWheelDrive) return;
            auto& motor = MotorController::Instance();
            if (motor.GetStatus().mode == MotorMode::Disarmed) {
                const bool armed = motor.Arm();
                ESP_LOGI(kPcbTag, "S2 arm request: %s", armed ? "accepted" : "refused");
            } else {
                motor.Disarm();
            }
        });
        function_button_.OnLongPress([this]() {
            if (kPoweredDrive && s2_stopped_on_press_) return;
            auto& motor = MotorController::Instance();
            if (motor.ClearEmergency()) {
                ESP_LOGI(kPcbTag, "Emergency cleared; still disarmed");
            } else {
                motor.EmergencyStop();
            }
        });
        ESP_LOGI(kPcbTag, "%s", kFourWheelDrive ? "S1 chat; web arm/disarm; S2 emergency/clear"
                                               : "S1 chat; S2 click arm/disarm, hold emergency/clear");
    }
#endif

    void InitializeDisplay() {
        spi_bus_config_t bus = {};
        bus.mosi_io_num = DISPLAY_MOSI_PIN;
        bus.miso_io_num = GPIO_NUM_NC;
        bus.sclk_io_num = DISPLAY_CLK_PIN;
        bus.quadwp_io_num = GPIO_NUM_NC;
        bus.quadhd_io_num = GPIO_NUM_NC;
        bus.max_transfer_sz = DISPLAY_WIDTH * DISPLAY_HEIGHT * sizeof(uint16_t);
        ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO));

        esp_lcd_panel_io_spi_config_t io_cfg = {};
        io_cfg.cs_gpio_num = DISPLAY_CS_PIN;
        io_cfg.dc_gpio_num = DISPLAY_DC_PIN;
        io_cfg.spi_mode = DISPLAY_SPI_MODE;
        io_cfg.pclk_hz = DISPLAY_SPI_CLOCK_HZ;
#ifdef WALL_E_PCB_V11
        io_cfg.pclk_hz = kSpiClockHz;
        ESP_LOGI(kPcbTag, "ST7789 SPI2 mode %d, %d Hz; SCLK=%d MOSI=%d RST=%d DC=%d CS=%d",
                 io_cfg.spi_mode, io_cfg.pclk_hz, DISPLAY_CLK_PIN, DISPLAY_MOSI_PIN,
                 DISPLAY_RST_PIN, DISPLAY_DC_PIN, DISPLAY_CS_PIN);
#endif
        io_cfg.trans_queue_depth = 10;
        io_cfg.lcd_cmd_bits = 8;
        io_cfg.lcd_param_bits = 8;
        esp_lcd_panel_io_handle_t io = nullptr;
        ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi(SPI2_HOST, &io_cfg, &io));

        esp_lcd_panel_dev_config_t panel_cfg = {};
        panel_cfg.reset_gpio_num = DISPLAY_RST_PIN;
        panel_cfg.rgb_ele_order = DISPLAY_RGB_ORDER;
        panel_cfg.bits_per_pixel = 16;
        esp_lcd_panel_handle_t panel = nullptr;
        ESP_ERROR_CHECK(esp_lcd_new_panel_st7789(io, &panel_cfg, &panel));
        ESP_ERROR_CHECK(esp_lcd_panel_reset(panel));
#ifdef WALL_E_PCB_V11
        // Allow completion of reset even if the panel was previously awake.
        vTaskDelay(pdMS_TO_TICKS(120));
#endif
        ESP_ERROR_CHECK(esp_lcd_panel_init(panel));
        ESP_ERROR_CHECK(esp_lcd_panel_invert_color(panel, DISPLAY_INVERT_COLOR));
        ESP_ERROR_CHECK(esp_lcd_panel_swap_xy(panel, DISPLAY_SWAP_XY));
        ESP_ERROR_CHECK(esp_lcd_panel_mirror(panel, DISPLAY_MIRROR_X, DISPLAY_MIRROR_Y));
#ifdef WALL_E_PCB_V11
        ShowPanelTest(io, panel);
#endif
        display_ = new WallEDisplay(io, panel, DISPLAY_WIDTH, DISPLAY_HEIGHT,
                                     DISPLAY_OFFSET_X, DISPLAY_OFFSET_Y,
                                     DISPLAY_MIRROR_X, DISPLAY_MIRROR_Y, DISPLAY_SWAP_XY);
    }

public:
    WallES3Board() {
        WallEAudioCodec::InitializeAmplifierMute();
        InitializeDisplay();
#ifdef WALL_E_PCB_V11
        MotorController::Instance().Init();
        InitializeButtons();
#else
        ESP_LOGW("WallES3", "BL wiring and microphone model unconfirmed; no backlight GPIO control");
#endif
    }

#ifdef WALL_E_PCB_V11
    void SetPowerSaveLevel(PowerSaveLevel level) override {
#ifdef WALL_E_WIFI_AB_FORCE_NONE
        level = PowerSaveLevel::PERFORMANCE;
#endif
        WifiBoard::SetPowerSaveLevel(level);

        wifi_ps_type_t active;
        const esp_err_t result = esp_wifi_get_ps(&active);
        if (result != ESP_OK) {
            ESP_LOGW(kPcbTag, "Wi-Fi A/B STA mode readback failed: %s", esp_err_to_name(result));
            return;
        }
        const char* mode = "unknown";
        switch (active) {
            case WIFI_PS_NONE: mode = "NONE"; break;
            case WIFI_PS_MIN_MODEM: mode = "MIN_MODEM"; break;
            case WIFI_PS_MAX_MODEM: mode = "MAX_MODEM"; break;
            default: break;
        }
        ESP_LOGI(kPcbTag, "Wi-Fi A/B effective STA mode: %s", mode);
    }

    void SetNetworkEventCallback(NetworkEventCallback callback) override {
        WifiBoard::SetNetworkEventCallback(
            [this, callback = std::move(callback)](NetworkEvent event, const std::string& data) {
                auto& motor = MotorController::Instance();
                if (event == NetworkEvent::Connected) {
#ifdef WALL_E_WIFI_AB_FORCE_NONE
                    SetPowerSaveLevel(PowerSaveLevel::PERFORMANCE);
#endif
                    motor.NetworkReady(true);
                } else if (event == NetworkEvent::Disconnected ||
                           event == NetworkEvent::WifiConfigModeEnter) {
                    motor.NetworkReady(false);
                }
                if (callback) callback(event, data);
            });
    }

    void StartNetwork() override {
        WifiBoard::StartNetwork();
        if (xTaskCreate([](void*) {
                if (!MotorHttpStart()) ESP_LOGE(kPcbTag, "Motor HTTP service unavailable");
                vTaskDelete(nullptr);
            }, "walle_motor_http", 4096, nullptr, 4, nullptr) != pdPASS) {
            ESP_LOGE(kPcbTag, "Cannot create motor HTTP start task");
        }
    }

    void OnSpeechCaptureStarted() override {
        const auto status = MotorController::Instance().GetStatus();
        std::lock_guard lock(speech_capture_mutex_);
        speech_capture_generation_ = status.mode == MotorMode::Idle ? status.generation : 0;
        speech_capture_deadline_us_ = esp_timer_get_time() + 4'000'000;
    }

    void OnSpeechCaptureReset() override {
        std::lock_guard lock(speech_capture_mutex_);
        speech_capture_generation_ = 0;
    }

    void OnRecognizedSpeech(std::string_view text) override {
        // Consume one result per recent local speech capture, even if it is ordinary dialogue.
        uint32_t generation = 0;
        if (Application::GetInstance().GetDeviceState() == kDeviceStateListening) {
            std::lock_guard lock(speech_capture_mutex_);
            if (esp_timer_get_time() <= speech_capture_deadline_us_) {
                generation = speech_capture_generation_;
            }
            speech_capture_generation_ = 0;
        }
        MotorController::Instance().RecognizedSpeech(text, generation);
    }

    void OnLocalSpeechCommand(std::string_view text) override {
        auto& app = Application::GetInstance();
        if (app.GetDeviceState() != kDeviceStateListening) {
            ESP_LOGI(kPcbTag, "Local command ignored: conversation is not listening");
            return;
        }

        const auto generation = MotorController::Instance().GetStatus().generation;
        app.Schedule([command = std::string(text), generation]() {
            auto& app = Application::GetInstance();
            if (app.GetDeviceState() != kDeviceStateListening) return;
            auto& motor = MotorController::Instance();
            if (command == "关机") {
                motor.Disarm();
                app.EnterVoiceStandby();
                ESP_LOGI(kPcbTag, "Voice standby");
            } else {
                motor.LocalSpeechCommand(command, generation);
            }
        });
    }
#endif

    AudioCodec* GetAudioCodec() override {
        static WallEAudioCodec codec;
        return &codec;
    }

    Display* GetDisplay() override { return display_; }
    Backlight* GetBacklight() override { return nullptr; }
};

DECLARE_BOARD(WallES3Board);
