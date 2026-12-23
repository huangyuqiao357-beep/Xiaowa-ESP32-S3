# WALL-E S3 — V7.0 hardware baseline and V7.1 static expressions

## WALL-E PCB V1.1 (NPTH_FIXED)

Build the PCB variant with `python -B scripts/build.py wall-e-s3 --name
wall-e-s3-pcb-v1-1 --language zh-CN`. It uses the original board type and partition
layout with a distinct variant name. Update the application partition only on
an existing device with the matching partition table.

J1 uses SPI2 mode 0 at 10 MHz with active-low RST on GPIO8, DC on GPIO9,
CS on GPIO10, MOSI on GPIO11 and SCLK on GPIO12. VCC and BL are wired to 3V3.
The board waits after reset and sends red, green and blue bands before LVGL.
Seeing the bands verifies that the panel accepts commands and pixel data.

The two TB6612 modules share STBY on GPIO38 with the PCB's 10 kΩ pulldown.
The left PWM and direction pins are GPIO1 / GPIO47 / GPIO7, and the right
ones are GPIO13 / GPIO14 / GPIO21. Each module drives its two channels together.
Firmware drives all motor signals low before NVS initialization. S1 (GPIO2)
opens or closes conversation. S2 (GPIO40) logs a click. Both buttons use
pull-ups and are active low. Pressing both for about two seconds requests the
local motor test. It pulses one side at a time, checks both buttons throughout
each pulse and returns STBY low. It requires both buttons to have been released
together after boot and between tests. Keep VM disconnected for initial tests.

The sections below describe the original development-board variant.

Identity: `wall-e-s3`; variant: `wall-e-s3-n16r8-st7789-240x240-nvs-preserve`.
ESP32-S3 N16R8: 16MB Quad SPI flash, 8MB Octal PSRAM. Existing 16MB
partition/default memory settings are retained; this variant enables the PSRAM
startup memory test and refuses to ignore missing PSRAM. No flash/erase operations
are part of the build.

| Peripheral | Signals / GPIO |
|---|---|
| ST7789 240x240 | CS10 DC9 RST8 MOSI11 SCLK12; SPI2 |
| I2S microphone | BCLK15 WS16 DIN17; I2S1 RX; L/R physically grounded |
| MAX98357A | BCLK4 LRCLK5 DOUT6 SD_MODE18; I2S0 TX |

BL wiring is unknown: no GPIO, PWM driver, or brightness capability is created.
Buttons, lamps, LEDs, cameras, motors and SD cards are not assumed present.

Audio input uses upstream generic Philips I2S, 32-bit left slot at 16kHz, with
the upstream input conversion. The microphone model is not yet confirmed: slot,
valid-bit alignment and gain still need physical verification. Change the board
slot macro or add a board-local Read override when device evidence is available.
No ES8311 or other external I2C codec is initialized.

Output is 48kHz, supported by both MAX98357A and the Opus decoder; network/server
rates remain independent and use the existing AudioService resampler. 24kHz is
excluded by the current ADI datasheet, and 32kHz is not an Opus initialization
rate. Input/encoder/AFE remain 16kHz. No playback reference is supplied; device
AEC is disabled. Audio capture and playback can use their independent I2S ports.

SD_MODE is low before display initialization. The board codec preloads silence
while TX is disabled, starts I2S, then enables the amp for nonzero volume. Stop
mutes the amp before disabling TX; volume zero also pulls SD low. Calls are
serialized separately from the upstream I/O mutex. Restart behavior, clock/data
timing, pop noise and the module's SD pull-up circuit need hardware testing.
Upstream Start() restores persisted audio volume and normalizes zero to 10;
this board does not introduce a persistent mute feature.

Display parameters are provisional: SPI mode 0 / 20MHz, RGB565, RGB order,
inversion enabled, zero offsets, no rotation/mirroring. They are explicit initial
test parameters, not evidence about the unknown screen module. Existing
SpiLcdDisplay uses 20-line DMA partial refresh; no WALL-E animations are added.

Build after setting the project-local environment:

```powershell
python -B scripts/build.py wall-e-s3 --name wall-e-s3-n16r8-st7789-240x240-nvs-preserve --language zh-CN
```

Sources: [ADI MAX98357A/B datasheet, LRCLK/SD_MODE sections](https://www.analog.com/media/en/technical-documentation/data-sheets/max98357a-max98357b.pdf),
[Opus decoder sample rates](https://www.opus-codec.org/docs/opus_api-1.6/group__opus__decoder.html).

Compilation validates integration only; display visibility, microphone channel
and level, speaker playback, PSRAM initialization, Wi-Fi and cloud dialogue have
not been validated on hardware. Preserve the original firmware separately.

## NVS preservation candidate

This candidate selects `partitions/v2/wall-e-s3-nvs-preserve-16m.csv`.
`nvs_legacy` stays at 0x9000/0x5000 with the SDK readonly flag. It is never
initialized, opened, migrated or included as a flash payload by this board.
The early Board::InitializeNvs override checks all seven partition definitions
before any Board/Settings constructor can run, then initializes only the default
runtime `nvs` at 0x11000/0xF000. Errors abort startup without an erase retry.
Other boards retain the weak default NVS initialization policy.

The build generates `nvs.bin` for the new runtime region from nvs_initial.csv.
It contains only walle_meta:layout=1, not old UUID, Wi-Fi or calibration values.
It must be included for a first installation because that region contains old
application bytes in the current device backup. Do not overwrite runtime nvs.bin
on subsequent updates: that would reset newly saved runtime settings.

No automatic migration is implemented. Wi-Fi must be provisioned again; a new
board UUID will be generated on first normal startup unless an approved migration
is performed beforehand. Existing Wi-Fi manager/reset APIs address only default
`nvs`; readonly legacy is not their target. Library recovery/writes to the new
runtime NVS remain normal behavior and are not claimed to be read-only.

OTA metadata moves to 0xE000. The two 0x3F0000 application slots and 8MB assets
are unchanged. Do not use a merged image: its padding would cover legacy NVS.
The readonly flag is enforced by SDK partition/NVS APIs, not by the ROM flasher.

Configuration validates the complete selected table before registering the NVS
seed and rejects a stale phase-1/default table. This variant sets
preserve_partition_holes: the canonical builder skips merge-bin and refuses
the merged-only --zip option. Use the verified segmented delivery; an old merged
file left in a reused build directory is not a preservation firmware.

## V7.1 phase 1: static NORMAL

This independent work copy adds `WallEDisplay`, derived from `SpiLcdDisplay`.
The existing ST7789 panel, SPI2 bus, RGB565 byte swap, LVGL task and 20-line DMA
strip are reused. Parent SetupUI keeps the status bar, notifications, subtitles,
preview layer and theme handling. Only the central emoji is replaced.

The canvas is exactly 194x84 at screen (23,73), with V4's white 78x84 eyes,
cyan radius-22 irises and black radius-11 pupils. A single 32,592-byte buffer is
allocated explicitly in PSRAM and rendered once. No extra task, timer, animated
loop, full-screen buffer or Arduino runtime dependency is added. Canvas allocation
failure retains the parent UI without consuming the audio/DMA SRAM reserve.

All emotion requests deliberately leave NORMAL in place in this phase. The
original protocol, state machine, audio callbacks and Settings behavior are
unchanged. This is not yet the eight-expression or talking-mouth implementation.

The pure C++ rasterizer retains Adafruit_GFX's BSD notice. Its output is tested
against V4's midpoint-raster reference, including guard words and invalid buffer
rejection. Build success and this pixel comparison do not prove physical color,
orientation, layer appearance or audio-under-display load on hardware.

For a later authorized V7.1 update, keep the already provisioned runtime NVS;
do not rerun the V7.0 first-install seed. No flashing commands are part of this
phase's build or test scripts.

## V7.1 phase 2: eight static expressions

`WallEFace::Render(Expression, pixels, capacity)` is the unified bounded entry
for NORMAL/HAPPY/SURPRISED/ANGRY/SLEEPY/THINKING/LISTENING/SPEAKING. V4's geometry,
classic ?/Zz glyphs and RGB565 palette are preserved. SPEAKING has a fixed open
mouth; there are no blink/mouth/eye animations or random demonstration loops.

`WallEDisplay::SetExpression` requests a static face directly; the next typed
activity/mood event takes over. `SetActivity` updates a small display controller,
and `SetEmotion` maps supported cloud mood strings. These producers never draw
or acquire the LVGL mutex. A single 33ms timer in the existing LVGL task renders
only when the latest requested face differs from the displayed face. All faces
reuse the same persistent 32,592-byte PSRAM canvas and existing DMA strip.

Playback has foreground priority: a known happy/surprised/angry mood is shown
during a reply, otherwise the fixed SPEAKING face. A queued reply or valid STT
result without PCM output shows THINKING. Actual input readiness shows LISTENING.
Idle clears the prior turn after any queued tail drains; sleep applies outside
an active conversation. VAD pauses and ordinary network errors are not emotions.
Unsupported cloud mood strings are ignored; neutral/normal clears the mood.
Out-of-turn moods after idle/cancel are ignored, so a delayed emotion cannot
remain stuck on the idle screen. Tagged notification content is distinguished
from its untagged popup by the existing playback id; no audio tags are changed.

Generic DisplayActivity events do not add device states. Application publishes
them at existing state/STT/TTS/abort/software-drain boundaries. An optional
AudioService observer reports the PCM OutputData boundary by setting a main-loop
event bit only. Its queues, samples, codecs, I2S and amplifier code are unchanged.
TTS-stop does not imply drain; pending PCM, including PCM not output yet, is
preserved in the UI until the existing queue/in-flight drain check. This is not
a measurement of the final physical speaker/DMA sample or acoustic latency.

The parent status/subtitle/notification/preview/theme objects and ordering remain
inherited. Allocation/timer/stride failure retains the original UI. Real LVGL
composition, SPI byte order, panel clipping, PSRAM-failure injection, preview/theme
behavior and long-run heap stability are explicitly unverified in this offline
Windows environment, which lacks an executable host C++/LVGL port. Raster tests
and compile-time controller traces must not be presented as those validations.
