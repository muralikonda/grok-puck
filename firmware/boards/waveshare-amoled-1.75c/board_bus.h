// Shared between this board's board.c and audio.c: the I2C bus (touch, AXP2101, ES8311 codec,
// ES7210 mic ADC, QMI8658 IMU), started by board_init().
#pragma once

#include "driver/i2c_master.h"

i2c_master_bus_handle_t board_i2c_bus(void);
