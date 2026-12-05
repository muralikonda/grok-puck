// The Waveshare ESP32-S3-Touch-AMOLED-1.75C (board.h says what each value means).
// A round 466×466 AMOLED watch-style board with CO5300 display, CST9217 touch, ES8311 codec,
// ES7210 mic ADC, AXP2101 PMU with battery support, and QMI8658 IMU.
// Pin assignments from Waveshare's schematic and example code:
// https://github.com/waveshareteam/ESP32-S3-Touch-AMOLED-1.75C
#pragma once

#define BOARD_NAME "waveshare-amoled-1.75c"

#define BOARD_LCD_SIZE 466  // round panel, 466 x 466
#define BOARD_LCD_WIDTH BOARD_LCD_SIZE
#define BOARD_LCD_HEIGHT BOARD_LCD_SIZE

#define BOARD_HAS_TOUCH 1
#define BOARD_HAS_MICROPHONE 1
#define BOARD_HAS_SPEAKER 1
#define BOARD_OLED 1  // an AMOLED: the face drifts slowly, against burn-in

// This board has an AXP2101 PMU with battery monitoring and charging.
#define BOARD_HAS_BATTERY 1
