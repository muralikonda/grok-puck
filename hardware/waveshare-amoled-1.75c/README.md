# Waveshare ESP32-S3-Touch-AMOLED-1.75C

A round 1.75" 466×466 AMOLED watch-style development board with touch, speaker, dual microphones,
6-axis IMU, and AXP2101 power management (battery support). Its firmware board is
`waveshare-amoled-1.75c`, with its own Install button on the [installer page](https://e-roy.github.io/grok-puck/)
(spec §4.8).

## Bill of materials

| Qty | Part | Notes | Where to buy |
|---|---|---|---|
| 1 | Waveshare **ESP32-S3-Touch-AMOLED-1.75C** | 1.75" 466×466 round AMOLED touch display, ESP32-S3 (8 MB PSRAM, 32 MB flash), CO5300 display driver, CST9217 touch, ES8311 codec with speaker, ES7210 mic ADC with dual digital microphones, AXP2101 PMU with battery support, QMI8658 6-axis IMU | [Amazon](https://www.amazon.com/dp/B0DSVK5576?tag=grok-puck-20) |
| 1 | Any USB cable that carries data | USB-C at the board's end. Installing the firmware needs one that carries data, not just power | any |
| 1 | 5 V USB charger | the device runs on USB power; a battery can provide backup power | any |
| 1 | 3.7 V LiPo battery (optional) | single-cell battery for portable use; connects to the board's JST battery connector | any |

As an Amazon Associate I earn from qualifying purchases.

## What's supported

Supported: the face, touch (hold to talk), speaking and listening, Wi-Fi setup, and battery monitoring
(percentage, voltage, charging state) work with an always-on bridge and real speech services.

## Battery support

This board includes an AXP2101 power management unit that provides:
- Battery percentage (0–100%)
- Battery voltage monitoring
- Charging state detection
- Low battery warnings

The firmware reads battery state through the board's `board_battery_*()` functions when
`BOARD_HAS_BATTERY=1` is defined (enabled by default for this board).

## Hardware details

| Component | Chip | Interface | I2C Address |
|---|---|---|---|
| Display | CO5300 | QSPI | - |
| Touch | CST9217 | I2C | 0x5A |
| Audio codec | ES8311 | I2C + I2S | 0x18 |
| Mic ADC | ES7210 | I2C + I2S | 0x40 |
| PMU | AXP2101 | I2C | 0x34 |
| IMU | QMI8658 | I2C | 0x6B |

### Pin assignments

From Waveshare's schematic and example code.

| Function | GPIO |
|---|---|
| I2C SDA | 15 |
| I2C SCL | 14 |
| LCD QSPI SCK | 38 |
| LCD QSPI D0 | 4 |
| LCD QSPI D1 | 5 |
| LCD QSPI D2 | 6 |
| LCD QSPI D3 | 7 |
| LCD CS | 12 |
| LCD RST | 1 |
| LCD TE | 13 |
| Touch INT | 11 |
| Touch RST | 2 |
| I2S MCLK | 16 |
| I2S BCLK | 9 |
| I2S WS | 45 |
| I2S DOUT | 8 |
| I2S DIN | 10 |
| AMP enable | 46 |
| BOOT button | 0 |
| PWR sense | 3 |

## Known issues

- **Build-verified only**: this board support has been verified to compile successfully but has not
  been tested on actual hardware. If you have this board and can test it, please report your findings.
