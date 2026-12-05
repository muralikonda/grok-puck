// Board bring-up for the Waveshare ESP32-S3-Touch-AMOLED-1.75C. A round 466×466 AMOLED watch-style
// board with CO5300 QSPI display, CST9217 capacitive touch, and AXP2101 PMU for battery management.
// Pin assignments from Waveshare's schematic and example code:
// https://github.com/waveshareteam/ESP32-S3-Touch-AMOLED-1.75C
// https://files.waveshare.com/wiki/ESP32-S3-Touch-AMOLED-1.75C/ESP32-S3-Touch-AMOLED-1.75C-schematic.pdf
#include "board.h"

#include "board_bus.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/spi_master.h"
#include "esp_lcd_co5300.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_touch_cst92xx.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "board";

#define CHECK(call)                                                        \
    do {                                                                   \
        esp_err_t err_ = (call);                                           \
        if (err_ != ESP_OK) {                                              \
            ESP_LOGE(TAG, "%s failed: %s", #call, esp_err_to_name(err_));  \
            return err_;                                                   \
        }                                                                  \
    } while (0)

// Shared I2C bus: CST9217 touch (0x5A), AXP2101 PMU (0x34), ES8311 codec (0x18), ES7210 mic (0x40),
// QMI8658 IMU (0x6B). From the schematic.
#define PIN_I2C_SDA GPIO_NUM_15
#define PIN_I2C_SCL GPIO_NUM_14
#define I2C_HZ 400000

// Display on QSPI (CO5300). From the schematic.
#define LCD_HOST SPI2_HOST
#define PIN_LCD_SCK GPIO_NUM_38
#define PIN_LCD_D0 GPIO_NUM_4
#define PIN_LCD_D1 GPIO_NUM_5
#define PIN_LCD_D2 GPIO_NUM_6
#define PIN_LCD_D3 GPIO_NUM_7
#define PIN_LCD_CS GPIO_NUM_12
#define PIN_LCD_RST GPIO_NUM_1
#define PIN_LCD_TE GPIO_NUM_13

// Touch (CST9217). From the schematic.
#define PIN_TOUCH_INT GPIO_NUM_11
#define PIN_TOUCH_RST GPIO_NUM_2

// Buttons. From the schematic.
#define PIN_BOOT GPIO_NUM_0
#define PIN_PWR_SENSE GPIO_NUM_3  // PWR button sense from AXP2101 SYS_OUT

// AXP2101 PMU I2C address and registers. From AXP2101 datasheet.
#define AXP2101_ADDR 0x34
#define AXP2101_STATUS1 0x00
#define AXP2101_STATUS2 0x01
#define AXP2101_CHARGE_GAUGE_WDT_CTRL 0x18
#define AXP2101_ADC_DATA_VBAT_H 0x34
#define AXP2101_ADC_DATA_VBAT_L 0x35
#define AXP2101_BAT_DET_CTRL 0x68
#define AXP2101_BAT_PERCENT 0xA4

#define LVGL_BUFFER_LINES 40

static i2c_master_bus_handle_t i2c_bus;
static i2c_master_dev_handle_t axp_dev;
static esp_lcd_panel_handle_t panel;

i2c_master_bus_handle_t board_i2c_bus(void) { return i2c_bus; }

static esp_err_t init_buttons(void) {
    gpio_config_t boot = {.pin_bit_mask = 1ULL << PIN_BOOT, .mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE};
    CHECK(gpio_config(&boot));
    gpio_config_t pwr = {.pin_bit_mask = 1ULL << PIN_PWR_SENSE, .mode = GPIO_MODE_INPUT};
    return gpio_config(&pwr);
}

static esp_err_t init_i2c(void) {
    i2c_master_bus_config_t cfg = {
        .i2c_port = I2C_NUM_0,
        .sda_io_num = PIN_I2C_SDA,
        .scl_io_num = PIN_I2C_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    return i2c_new_master_bus(&cfg, &i2c_bus);
}

// Reset the display and touch via their GPIO reset lines.
static esp_err_t reset_display_and_touch(void) {
    gpio_config_t rst_cfg = {
        .pin_bit_mask = (1ULL << PIN_LCD_RST) | (1ULL << PIN_TOUCH_RST),
        .mode = GPIO_MODE_OUTPUT,
    };
    CHECK(gpio_config(&rst_cfg));
    gpio_set_level(PIN_LCD_RST, 0);
    gpio_set_level(PIN_TOUCH_RST, 0);
    vTaskDelay(pdMS_TO_TICKS(20));
    gpio_set_level(PIN_LCD_RST, 1);
    gpio_set_level(PIN_TOUCH_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(150));
    return ESP_OK;
}

// Initialize the AXP2101 PMU: enable battery detection and the fuel gauge.
static esp_err_t init_axp2101(void) {
    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = AXP2101_ADDR,
        .scl_speed_hz = I2C_HZ,
    };
    esp_err_t err = i2c_master_bus_add_device(i2c_bus, &dev_cfg, &axp_dev);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "AXP2101 not found at 0x%02x; battery functions unavailable", AXP2101_ADDR);
        axp_dev = NULL;
        return ESP_OK;  // non-fatal: the board may not have a battery
    }
    // Enable battery detection (bit 0 of register 0x68).
    uint8_t buf[2];
    buf[0] = AXP2101_BAT_DET_CTRL;
    if (i2c_master_transmit_receive(axp_dev, buf, 1, buf + 1, 1, 100) == ESP_OK) {
        buf[1] |= 0x01;
        uint8_t cmd[2] = {AXP2101_BAT_DET_CTRL, buf[1]};
        i2c_master_transmit(axp_dev, cmd, 2, 100);
    }
    // Enable fuel gauge (bit 3 of register 0x18).
    buf[0] = AXP2101_CHARGE_GAUGE_WDT_CTRL;
    if (i2c_master_transmit_receive(axp_dev, buf, 1, buf + 1, 1, 100) == ESP_OK) {
        buf[1] |= 0x08;
        uint8_t cmd[2] = {AXP2101_CHARGE_GAUGE_WDT_CTRL, buf[1]};
        i2c_master_transmit(axp_dev, cmd, 2, 100);
    }
    ESP_LOGI(TAG, "AXP2101 PMU initialized");
    return ESP_OK;
}

// Waveshare's start-up commands for the CO5300, except: brightness (0x51) starts at 0, so nothing
// shows until the first frame is drawn.
static const co5300_lcd_init_cmd_t LCD_INIT[] = {
    {0xFE, (uint8_t[]){0x00}, 1, 0},
    {0xC4, (uint8_t[]){0x80}, 1, 0},
    {0x35, (uint8_t[]){0x00}, 1, 0},
    {0x53, (uint8_t[]){0x20}, 1, 0},
    {0x51, (uint8_t[]){0x00}, 1, 0},
    {0x63, (uint8_t[]){0xFF}, 1, 0},
    {0x2A, (uint8_t[]){0x00, 0x00, 0x01, 0xD1}, 4, 0},  // 466 columns
    {0x2B, (uint8_t[]){0x00, 0x00, 0x01, 0xD1}, 4, 0},  // 466 rows
    {0x11, NULL, 0, 100},
    {0x29, NULL, 0, 0},
};

void board_set_backlight(int percent) {
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;
    if (!panel) return;
    lvgl_port_lock(0);
    esp_lcd_panel_co5300_set_brightness(panel, (uint8_t)percent);
    lvgl_port_unlock();
}

bool board_boot_pressed(void) {
    return gpio_get_level(PIN_BOOT) == 0;
}

// Wraps the touch driver's read for two things:
// - A failed read counts as "no touch" (esp_lvgl_port aborts on any touch read error).
// - A finger that goes missing for a moment in the middle of a press would be a release followed by a
//   new tap for LVGL: a touch only ends after TOUCH_RELEASE_MS without a finger.
#define TOUCH_RELEASE_MS 120

static esp_err_t (*driver_read_data)(esp_lcd_touch_handle_t tp);

static esp_err_t touch_read_data(esp_lcd_touch_handle_t tp) {
    static int64_t next_warning_us;
    static int64_t last_touch_us = INT64_MIN / 2;
    static int64_t gap_since_us;
    static esp_lcd_touch_point_data_t last_point;

    const esp_err_t err = driver_read_data(tp);
    const int64_t now = esp_timer_get_time();
    if (err != ESP_OK) {
        portENTER_CRITICAL(&tp->data.lock);
        tp->data.points = 0;
        portEXIT_CRITICAL(&tp->data.lock);
        if (now >= next_warning_us && now - last_touch_us < 2 * 1000 * 1000) {
            ESP_LOGW(TAG, "touch read failed (%s); polling continues", esp_err_to_name(err));
            next_warning_us = now + 10 * 1000 * 1000;
        }
    }

    portENTER_CRITICAL(&tp->data.lock);
    const bool touched = tp->data.points > 0;
    if (touched) {
        last_point = tp->data.coords[0];
    } else if (now - last_touch_us < TOUCH_RELEASE_MS * 1000) {
        tp->data.points = 1;
        tp->data.coords[0] = last_point;
    }
    portEXIT_CRITICAL(&tp->data.lock);

    if (touched) {
        if (gap_since_us) ESP_LOGI(TAG, "touch: bridged a %d ms gap", (int)((now - gap_since_us) / 1000));
        gap_since_us = 0;
        last_touch_us = now;
    } else if (now - last_touch_us < TOUCH_RELEASE_MS * 1000) {
        if (!gap_since_us) gap_since_us = now;
    } else {
        gap_since_us = 0;
    }
    return ESP_OK;
}

// The CO5300 only accepts windows that start on an even column and row and end on an odd one.
static void even_rounder(lv_area_t *area) {
    area->x1 &= ~1;
    area->y1 &= ~1;
    area->x2 |= 1;
    area->y2 |= 1;
}

static esp_err_t init_touch(esp_lcd_touch_handle_t *touch) {
    esp_lcd_panel_io_i2c_config_t io_cfg = ESP_LCD_TOUCH_IO_I2C_CST92XX_CONFIG();
    io_cfg.scl_speed_hz = I2C_HZ;
    esp_lcd_panel_io_handle_t tp_io;
    CHECK(esp_lcd_new_panel_io_i2c(i2c_bus, &io_cfg, &tp_io));
    const esp_lcd_touch_config_t tp_cfg = {
        .x_max = BOARD_LCD_SIZE,
        .y_max = BOARD_LCD_SIZE,
        .rst_gpio_num = GPIO_NUM_NC,  // already reset above
        .int_gpio_num = GPIO_NUM_NC,  // LVGL polls
        .flags = {.mirror_x = 1, .mirror_y = 1},  // as in Waveshare's examples
    };
    CHECK(esp_lcd_touch_new_i2c_cst92xx(tp_io, &tp_cfg, touch));
    driver_read_data = (*touch)->read_data;
    (*touch)->read_data = touch_read_data;
    return ESP_OK;
}

esp_err_t board_init(void) {
    CHECK(init_buttons());
    CHECK(init_i2c());
    CHECK(reset_display_and_touch());
    CHECK(init_axp2101());

    ESP_LOGI(TAG, "display: QSPI bus and CO5300 466x466 AMOLED panel");
    const spi_bus_config_t bus = CO5300_PANEL_BUS_QSPI_CONFIG(PIN_LCD_SCK, PIN_LCD_D0, PIN_LCD_D1, PIN_LCD_D2, PIN_LCD_D3,
                                                              BOARD_LCD_SIZE * LVGL_BUFFER_LINES * sizeof(uint16_t));
    CHECK(spi_bus_initialize(LCD_HOST, &bus, SPI_DMA_CH_AUTO));
    const esp_lcd_panel_io_spi_config_t io_cfg = CO5300_PANEL_IO_QSPI_CONFIG(PIN_LCD_CS, NULL, NULL);
    esp_lcd_panel_io_handle_t lcd_io;
    CHECK(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)LCD_HOST, &io_cfg, &lcd_io));
    co5300_vendor_config_t vendor = {
        .init_cmds = LCD_INIT,
        .init_cmds_size = sizeof(LCD_INIT) / sizeof(LCD_INIT[0]),
        .flags.use_qspi_interface = 1,
    };
    esp_lcd_panel_dev_config_t panel_cfg = {
        .reset_gpio_num = GPIO_NUM_NC,  // already reset above
        .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB,
        .bits_per_pixel = 16,
        .vendor_config = &vendor,
    };
    CHECK(esp_lcd_new_panel_co5300(lcd_io, &panel_cfg, &panel));
    CHECK(esp_lcd_panel_reset(panel));
    CHECK(esp_lcd_panel_init(panel));
    CHECK(esp_lcd_panel_disp_on_off(panel, true));

    esp_lcd_touch_handle_t touch = NULL;
    ESP_LOGI(TAG, "touch: CST9217 on I2C (0x5A)");
    if (init_touch(&touch) != ESP_OK) {
        ESP_LOGE(TAG, "touch init failed; the face shows, but touch won't work");
        touch = NULL;
    }

    ESP_LOGI(TAG, "LVGL");
    const lvgl_port_cfg_t port_cfg = ESP_LVGL_PORT_INIT_CONFIG();
    CHECK(lvgl_port_init(&port_cfg));
    const lvgl_port_display_cfg_t disp_cfg = {
        .io_handle = lcd_io,
        .panel_handle = panel,
        .buffer_size = BOARD_LCD_SIZE * LVGL_BUFFER_LINES,
        .double_buffer = true,
        .hres = BOARD_LCD_SIZE,
        .vres = BOARD_LCD_SIZE,
        .rounder_cb = even_rounder,
        .color_format = LV_COLOR_FORMAT_RGB565,
        .flags = {.buff_dma = true, .swap_bytes = true},
    };
    lv_display_t *display = lvgl_port_add_disp(&disp_cfg);
    if (display == NULL) return ESP_FAIL;
    if (touch) {
        const lvgl_port_touch_cfg_t touch_cfg = {.disp = display, .handle = touch};
        if (lvgl_port_add_touch(&touch_cfg) == NULL) return ESP_FAIL;
    }
    return ESP_OK;
}

// Battery functions via the AXP2101 PMU.
int board_battery_percent(void) {
    if (!axp_dev) return -1;
    uint8_t reg = AXP2101_BAT_PERCENT;
    uint8_t percent = 0;
    if (i2c_master_transmit_receive(axp_dev, &reg, 1, &percent, 1, 100) != ESP_OK) return -1;
    return percent > 100 ? 100 : (int)percent;
}

int board_battery_voltage_mv(void) {
    if (!axp_dev) return 0;
    uint8_t reg = AXP2101_ADC_DATA_VBAT_H;
    uint8_t buf[2];
    if (i2c_master_transmit_receive(axp_dev, &reg, 1, buf, 2, 100) != ESP_OK) return 0;
    // 14-bit value: high 5 bits in buf[0], low 8 bits in buf[1]. 1 LSB = 1 mV.
    return (((buf[0] & 0x1F) << 8) | buf[1]);
}

bool board_battery_charging(void) {
    if (!axp_dev) return false;
    uint8_t reg = AXP2101_STATUS2;
    uint8_t status = 0;
    if (i2c_master_transmit_receive(axp_dev, &reg, 1, &status, 1, 100) != ESP_OK) return false;
    // Bits 6:5 of STATUS2 indicate charging state: 01=pre-charge, 10=CC, 11=CV (charging in progress).
    uint8_t chg_state = (status >> 5) & 0x07;
    return chg_state >= 1 && chg_state <= 3;
}

bool board_battery_present(void) {
    if (!axp_dev) return false;
    uint8_t reg = AXP2101_STATUS1;
    uint8_t status = 0;
    if (i2c_master_transmit_receive(axp_dev, &reg, 1, &status, 1, 100) != ESP_OK) return false;
    // Bit 3 of STATUS1: battery present.
    return (status & 0x08) != 0;
}
