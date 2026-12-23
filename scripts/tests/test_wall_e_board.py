import importlib.util
import json
import re
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]
BOARD = ROOT / 'main/boards/wall-e-s3'
SPEC = importlib.util.spec_from_file_location('wall_e_build', ROOT / 'scripts/build.py')
build = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(build)


class WallEHardwareContractTests(unittest.TestCase):
    def header(self):
        path = BOARD / 'config.h'
        self.assertTrue(path.is_file(), 'WALL-E hardware configuration is missing')
        return path.read_text(encoding='utf-8')

    def test_canonical_builder_discovers_unique_s3_identity(self):
        variants = build._collect_variants(idf_version=(6, 1, 0))
        selected = [v for v in variants if v['board'] == 'wall-e-s3']
        self.assertEqual({v['name'] for v in selected}, {
            'wall-e-s3-n16r8-st7789-240x240-nvs-preserve',
            'wall-e-s3-pcb-v1-1',
        })
        for variant in selected:
            self.assertEqual(variant['type'], 'wall-e-s3')
            self.assertEqual(variant['target'], 'esp32s3')
            self.assertEqual(variant['config'], 'CONFIG_BOARD_TYPE_WALL_E_S3')

    def test_user_wiring_contract_has_no_shared_gpio(self):
        header = self.header()
        expected = {'DISPLAY_CS_PIN': 10, 'DISPLAY_DC_PIN': 9, 'DISPLAY_RST_PIN': 8,
                    'DISPLAY_MOSI_PIN': 11, 'DISPLAY_CLK_PIN': 12,
                    'AUDIO_I2S_MIC_GPIO_SCK': 15, 'AUDIO_I2S_MIC_GPIO_WS': 16,
                    'AUDIO_I2S_MIC_GPIO_DIN': 17, 'AUDIO_I2S_SPK_GPIO_BCLK': 4,
                    'AUDIO_I2S_SPK_GPIO_LRCK': 5, 'AUDIO_I2S_SPK_GPIO_DOUT': 6,
                    'AUDIO_AMP_SD_PIN': 18}
        assigned = {name: int(value) for name, value in re.findall(
            r'^#define\s+(\w+)\s+GPIO_NUM_(\d+)\s*$', header, re.MULTILINE)}
        self.assertEqual(assigned, expected)
        self.assertEqual(len(set(assigned.values())), 12)
        self.assertRegex(header, r'#define DISPLAY_BACKLIGHT_PIN\s+GPIO_NUM_NC')

    def test_pcb_v11_controller_and_button_nets(self):
        expected = {'kMotorStandby': 38, 'kLeftPwm': 1, 'kLeftIn1': 47,
                    'kLeftIn2': 7, 'kRightPwm': 13, 'kRightIn1': 14,
                    'kRightIn2': 21, 'kChatButton': 2, 'kFunctionButton': 40}
        pins = {name: int(gpio) for name, gpio in re.findall(
            r'constexpr gpio_num_t (\w+) = GPIO_NUM_(\d+);', self.header())}
        self.assertEqual(pins, expected)

    def test_pcb_motor_pwm_does_not_require_ledc_fade_service(self):
        board = (BOARD / 'wall_e_board.cc').read_text(encoding='utf-8')
        controller = (BOARD / 'motor_controller.cc').read_text(encoding='utf-8')
        self.assertNotIn('ledc_', board)
        self.assertNotIn('ledc_set_duty_and_update', controller)
        self.assertIn('ledc_set_duty(kMode', controller)
        self.assertIn('ledc_update_duty(kMode', controller)

    def test_motor_reversal_stops_and_checks_both_outputs_before_direction(self):
        controller = (BOARD / 'motor_controller.cc').read_text(encoding='utf-8')
        apply = controller.split('void MotorController::Apply(', 1)[1].split(
            'void MotorController::StopLeftPair(', 1)[0]
        ordered = ['ledc_stop(kMode, kLeft.channel, 0)', 'ledc_stop(kMode, kRight.channel, 0)',
                   'esp_rom_delay_us(kPwmStopSettleUs)',
                   'gpio_get_level(kLeft.pwm) || gpio_get_level(kRight.pwm)',
                   'SetDirection(kLeft', 'SetDirection(kRight',
                   'reverse_after_us_ = esp_timer_get_time() + kReversePauseUs',
                   'esp_timer_get_time() < reverse_after_us_', 'SetDuty(kLeft']
        offsets = [apply.index(token) for token in ordered]
        self.assertEqual(sorted(offsets), offsets)
        self.assertEqual(set(re.findall(r'gpio_set_level\(kMotorStandby,\s*([^)]*)\)', apply)), {'0'})

    def test_left_pair_is_the_only_standby_enable_path_and_never_drives_right(self):
        project = (ROOT / 'CMakeLists.txt').read_text(encoding='utf-8')
        controller = (BOARD / 'motor_controller.cc').read_text(encoding='utf-8')
        self.assertRegex(project, r'option\(LEFT_PAIR_TEST "[^"]+" OFF\)')
        self.assertEqual(controller.count('gpio_set_level(kMotorStandby, 1)'), 1)
        self.assertIn('if constexpr (kLeftPairTest) {\n        ApplyLeftPair(now);\n        return;', controller)
        pair = controller.split('void MotorController::ApplyLeftPair(', 1)[1].split(
            'void MotorController::Wake(', 1)[0]
        self.assertNotIn('SetDuty(kRight', pair)
        self.assertLess(pair.index('policy_.Tick(now)'), pair.index('gpio_set_level(kMotorStandby, 1)'))
        self.assertLess(pair.index('SetDirection(kLeft, 1)'), pair.index('gpio_set_level(kMotorStandby, 1)'))
        stop = controller.split('void MotorController::StopLeftPair(', 1)[1].split(
            'void MotorController::ApplyLeftPair(', 1)[0]
        self.assertLess(stop.index('gpio_set_level(kMotorStandby, 0)'), stop.index('ledc_stop('))
        for side in ('kLeft', 'kRight'):
            self.assertIn(f'ledc_stop(kMode, {side}.channel, 0)', stop)

    def test_phone_checks_boot_before_dispatch(self):
        http = (BOARD / 'motor_http.cc').read_text(encoding='utf-8')
        gate = http.index('MatchesMotorBoot(')
        for call in ('.PhoneStart(', '.PhoneHeartbeat(', '.PhoneRelease(', '.EmergencyStop(', '.Stop('):
            self.assertLess(gate, http.index(call))

    def test_wifi_latency_baseline_is_on_by_default_and_scoped_to_the_v11_board(self):
        project = (ROOT / 'CMakeLists.txt').read_text(encoding='utf-8')
        main = (ROOT / 'main/CMakeLists.txt').read_text(encoding='utf-8')
        board = (BOARD / 'wall_e_board.cc').read_text(encoding='utf-8')
        self.assertRegex(project, r'option\(WALL_E_WIFI_AB_FORCE_NONE "[^"]+" ON\)')
        self.assertRegex(
            main, r'(?s)BOARD_NAME STREQUAL "wall-e-s3-pcb-v1-1"\).*?'
                  r'if\(WALL_E_WIFI_AB_FORCE_NONE\).*?'
                  r'COMPILE_DEFINITIONS WALL_E_WIFI_AB_FORCE_NONE=1\)')
        self.assertRegex(
            board, r'(?s)void SetPowerSaveLevel\(PowerSaveLevel level\) override \{\s*'
                   r'#ifdef WALL_E_WIFI_AB_FORCE_NONE\s*level = PowerSaveLevel::PERFORMANCE;'
                   r'\s*#endif\s*WifiBoard::SetPowerSaveLevel\(level\);.*?esp_wifi_get_ps')
        self.assertRegex(
            board, r'(?s)if \(event == NetworkEvent::Connected\) \{\s*'
                   r'#ifdef WALL_E_WIFI_AB_FORCE_NONE\s*SetPowerSaveLevel\(PowerSaveLevel::PERFORMANCE\);'
                   r'\s*#endif\s*motor.NetworkReady\(true\);')

    def test_output_rate_is_supported_by_both_amp_and_opus(self):
        rates = {name: int(value) for name, value in re.findall(
            r'^#define\s+(AUDIO_\w+_SAMPLE_RATE)\s+(\d+)', self.header(), re.MULTILINE)}
        self.assertEqual(rates['AUDIO_INPUT_SAMPLE_RATE'], 16000)
        self.assertEqual(rates['AUDIO_OUTPUT_SAMPLE_RATE'], 48000)
        self.assertIn(rates['AUDIO_OUTPUT_SAMPLE_RATE'], {8000, 16000, 48000})

    def test_n16r8_validation_profile_checks_psram(self):
        path = BOARD / 'config.json'
        self.assertTrue(path.is_file(), 'WALL-E release configuration is missing')
        cfg = json.loads(path.read_text(encoding='utf-8'))
        options = cfg['builds'][0]['sdkconfig_append']
        self.assertIn('CONFIG_SPIRAM_MEMTEST=y', options)
        self.assertIn('CONFIG_SPIRAM_IGNORE_NOTFOUND=n', options)


if __name__ == '__main__':
    unittest.main()
