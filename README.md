# 小瓦 V1.2 · 四电机语音版

基于 [小智 ESP32](https://github.com/78/xiaozhi-esp32) 的四轮机器人固件。ESP32-S3 负责语音交互、屏幕表情和运动控制。四台电机分成左右两组，手机浏览器可直接打开设备上的遥控页。

## 唤醒与硬件

唤醒词为 **小瓦**（`xiao wa`）。四驱版使用中文 MultiNet 7，检测阈值设为 0.20。已通过 ESP-IDF 6.1.0 完整编译，在生成的资源中核验了 `mn7_cn`、`fst` 和唤醒指令。本版尚未在实机复测唤醒率和电机动作。

**资源与应用须配套。** 如果旧资源只有“你好小智”，仅更新应用无法补上 MultiNet。确认分区布局并备份后，再按设备实际活动槽更新应用及位于 `0x800000` 的资源。已有设备不要覆盖 NVS、OTA 选择信息或引导程序。启动后在串口检查 `detector: MultiNet` 和 `Registered phrase: 小瓦 (wake)`，再对麦克风说“小瓦”并观察识别日志。

[硬件资料与五页原理图](hardware/README.md) · [PCB 与原理图工程](hardware/Xiaowa-R4.4.epro2) · [板载 BOM](hardware/BOM.csv) · [整车备料核对表](hardware/Vehicle-BOM.csv) · [接线表](hardware/Pinout.csv)

## 快速上手

1. 核对下方接线，架空车轮，确保可以随时切断电机电源。先在可信局域网内完成设备配网。
2. 在路由器的设备列表或串口日志中找到小瓦的 IP，手机连入同一子网，访问 `http://设备IP:8080/`。不要把遥控端口映射到公网。
3. 点「解锁」，先低速短按方向键，确认方向和松手停车。结束后点「锁定」。正常松手后仍处于待命状态。
4. 语音可说「前进」「后退」「左转」「右转」「停止」「紧急停止」。方向指令要求联网且已解锁，单次动作最长约 1 秒。遥控持续移动时，心跳超时 600 毫秒会停车并锁定。

## 构建

使用 ESP-IDF 6.1.0 和 ESP32-S3，Flash 容量 16 MB。在已加载 ESP-IDF 环境的终端中进入仓库根目录，保留随附的 `sdkconfig` 和 `dependencies.lock`。首次构建需要联网获取组件。

```sh
idf.py -B build -D BOARD_NAME=wall-e-s3-pcb-v1-1 -D FOUR_WHEEL_DRIVE=ON -D LEFT_PAIR_TEST=OFF -D DIRECT_PULSE_TEST=OFF -D SDKCONFIG=sdkconfig build
```

V1.2 沿用工程中的板型标识 `wall-e-s3-pcb-v1-1`。四驱开关默认关闭，请使用上面的完整命令。应用输出为 `build/xiaozhi.bin`，资源文件为 `build/generated_assets.bin`。

**刷写前先核对分区。** 本版使用 [16 MB 分区表](partitions/v2/wall-e-s3-nvs-preserve-16m.csv)，包含旧 NVS 保留区、当前 NVS、两个 OTA 槽和资源区。已有设备请先备份并确认活动槽、分区和资源兼容性。应用文件不能作为整片镜像写入地址 0。板级目录的历史说明涉及早期硬件和测试模式，当前四驱参数以本页为准。

## 接线与代码

| 模块 | GPIO |
| --- | --- |
| 左侧两电机 PWM / IN1 / IN2 | 1 / 47 / 7 |
| 右侧两电机 PWM / IN1 / IN2 | 13 / 14 / 21 |
| 两组驱动共用 STBY | 38 |
| 麦克风 SCK / WS / DIN | 15 / 16 / 17 |
| 扬声器 BCLK / LRCK / DOUT / 功放 SD | 4 / 5 / 6 / 18 |
| ST7789 240×240 CS / DC / RST / MOSI / CLK | 10 / 9 / 8 / 11 / 12 |
| S1 / S2 | 2 / 40 |

- [板级配置](main/boards/wall-e-s3/config.h) 和 [初始化](main/boards/wall-e-s3/wall_e_board.cc)
- [电机控制](main/boards/wall-e-s3/motor_controller.cc)、[运动状态与超时](main/boards/wall-e-s3/motor_policy.h)、[网页遥控与 API](main/boards/wall-e-s3/motor_http.cc)
- [语音指令](main/audio/wake_words/custom_wake_word.cc) 和 [应用事件处理](main/application.cc)

## 版本与验证

本版以 2026-12-15 四驱语音版 `voice-drive-stt` 为基础，更新了唤醒配置。启动记录显示四驱已启用，运行于 ota_0，ELF 标识前缀为 `071760bb8`。源码按当晚的变更记录撤回了后续「转圈」实验。下列 SHA-256 属于当时的应用文件，重新构建的时间戳等元数据可能不同。

```text
6ef6caab1272160fe759ebf54a9fd12ea6ad92e88e0a0c6abf3d1a5ef2624823
```

电机策略测试使用 C++20 编译期断言，网页测试使用 Node.js 模拟浏览器事件。可在已配置工具链的终端执行以下命令。

```sh
xtensa-esp-elf-g++ -std=c++20 -fsyntax-only scripts/tests/motor_policy_test.cpp scripts/tests/four_drive_policy_test.cpp
node scripts/tests/motor_http_page_test.cjs
```

保留上游 [MIT 许可证](LICENSE) 和 [中文说明](README_zh.md)。依赖组件遵循各自的许可证。
