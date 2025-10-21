/*
   This example code is in the Public Domain (or CC0 licensed, at your option.)

   Unless required by applicable law or agreed to in writing, this
   software is distributed on an "AS IS" BASIS, WITHOUT WARRANTIES OR
   CONDITIONS OF ANY KIND, either express or implied.
*/

#include <stdio.h>
#include <string.h>
#include <esp_log.h>
#include <esp_err.h>
#include <driver/i2c.h>
#include <ssd1306.h>

#include "app_display.h"
#include "app_scd40.h"

static const char *TAG = "app_display";

typedef struct {
    ssd1306_handle_t ssd1306_dev;
    uint8_t i2c_address;
    bool initialized;
} display_context_t;

static display_context_t s_display_ctx[DISPLAY_TYPE_MAX] = {0};
static bool s_i2c_initialized = false;

/**
 * @brief Send a command byte to the SSD1306 display
 *
 * @param i2c_address I2C address of the display
 * @param cmd Command byte to send
 * @return esp_err_t ESP_OK on success, error code on failure
 */
static esp_err_t ssd1306_send_command_to_address(uint8_t i2c_address, uint8_t cmd)
{
    i2c_cmd_handle_t i2c_cmd = i2c_cmd_link_create();
    if (i2c_cmd == NULL) {
        return ESP_ERR_NO_MEM;
    }

    esp_err_t ret = i2c_master_start(i2c_cmd);
    ret |= i2c_master_write_byte(i2c_cmd, (i2c_address << 1) | I2C_MASTER_WRITE, true);
    ret |= i2c_master_write_byte(i2c_cmd, 0x00, true);  // Command mode
    ret |= i2c_master_write_byte(i2c_cmd, cmd, true);   // Command byte
    ret |= i2c_master_stop(i2c_cmd);

    if (ret == ESP_OK) {
        ret = i2c_master_cmd_begin(DISPLAY_I2C_PORT, i2c_cmd, 1000 / portTICK_PERIOD_MS);
    }

    i2c_cmd_link_delete(i2c_cmd);
    return ret;
}

/**
 * @brief Flip the SSD1306 display orientation 180 degrees
 *
 * @param i2c_address I2C address of the display
 * @param flip true to flip display upside down, false for normal orientation
 * @return esp_err_t ESP_OK on success, error code on failure
 */
static esp_err_t ssd1306_flip_display_at_address(uint8_t i2c_address, bool flip)
{
    esp_err_t ret = ESP_OK;

    if (flip) {
        // Flip display upside down (180 degrees)
        ret |= ssd1306_send_command_to_address(i2c_address, 0xA0);  // Segment remap: column 127 mapped to SEG0
        ret |= ssd1306_send_command_to_address(i2c_address, 0xC8);  // COM output scan direction: remapped mode (COM[N-1] to COM0)
    } else {
        // Normal display orientation
        ret |= ssd1306_send_command_to_address(i2c_address, 0xA1);  // Segment remap: column 0 mapped to SEG0
        ret |= ssd1306_send_command_to_address(i2c_address, 0xC0);  // COM output scan direction: normal mode (COM0 to COM[N-1])
    }

    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to flip display orientation at 0x%02X: %s", i2c_address, esp_err_to_name(ret));
    }

    return ret;
}

static const char *get_system_mode_string(uint8_t mode)
{
    switch (mode) {
        case 0: return "OFF";
        case 1: return "AUTO";
        case 3: return "COOL";
        case 4: return "HEAT";
        case 5: return "EMRG";  // Emergency Heat
        case 6: return "PRECOOL";
        case 7: return "FAN";   // Fan Only
        case 8: return "DRY";   // Dry mode
        case 9: return "SLEEP";
        default: return "UNK";
    }
}

static const char *get_fan_mode_string(uint8_t mode)
{
    switch (mode) {
        case 0: return "OFF";
        case 1: return "LOW";
        case 2: return "MED";
        case 3: return "HIGH";
        case 4: return "ON";
        case 5: return "AUTO";
        case 6: return "SMART";
        default: return "UNK";
    }
}

static esp_err_t init_i2c_if_needed(void)
{
    if (s_i2c_initialized) {
        return ESP_OK;
    }

    // Initialize I2C
    i2c_config_t i2c_config = {
        .mode = I2C_MODE_MASTER,
        .sda_io_num = DISPLAY_I2C_SDA_GPIO,
        .scl_io_num = DISPLAY_I2C_SCL_GPIO,
        .sda_pullup_en = GPIO_PULLUP_ENABLE,
        .scl_pullup_en = GPIO_PULLUP_ENABLE,
        .master.clk_speed = DISPLAY_I2C_FREQ_HZ,
    };

    esp_err_t ret = i2c_param_config(DISPLAY_I2C_PORT, &i2c_config);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to configure I2C: %s", esp_err_to_name(ret));
        return ret;
    }

    ret = i2c_driver_install(DISPLAY_I2C_PORT, I2C_MODE_MASTER, 0, 0, 0);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to install I2C driver: %s", esp_err_to_name(ret));
        return ret;
    }

    s_i2c_initialized = true;
    ESP_LOGI(TAG, "I2C initialized successfully");
    return ESP_OK;
}

esp_err_t app_display_init_dual(void)
{
    esp_err_t ret = init_i2c_if_needed();
    if (ret != ESP_OK) {
        return ret;
    }

    bool at_least_one_display_ok = false;

    // Initialize AC display (0x3C)
    s_display_ctx[DISPLAY_TYPE_AC].i2c_address = DISPLAY_AC_I2C_ADDRESS;
    s_display_ctx[DISPLAY_TYPE_AC].ssd1306_dev = ssd1306_create(DISPLAY_I2C_PORT, DISPLAY_AC_I2C_ADDRESS);
    if (s_display_ctx[DISPLAY_TYPE_AC].ssd1306_dev == NULL) {
        ESP_LOGW(TAG, "Failed to create AC SSD1306 device at 0x%02X - display not connected", DISPLAY_AC_I2C_ADDRESS);
    } else {
        ret = ssd1306_init(s_display_ctx[DISPLAY_TYPE_AC].ssd1306_dev);
        if (ret != ESP_OK) {
            ESP_LOGW(TAG, "Failed to initialize AC SSD1306 at 0x%02X: %s - display not connected", DISPLAY_AC_I2C_ADDRESS, esp_err_to_name(ret));
            ssd1306_delete(s_display_ctx[DISPLAY_TYPE_AC].ssd1306_dev);
            s_display_ctx[DISPLAY_TYPE_AC].ssd1306_dev = NULL;
        } else {
            at_least_one_display_ok = true;
        }
    }

    // Complete AC display setup if initialization was successful
    if (s_display_ctx[DISPLAY_TYPE_AC].ssd1306_dev != NULL) {
        // Flip AC display upside down (180 degrees)
        ret = ssd1306_flip_display_at_address(DISPLAY_AC_I2C_ADDRESS, true);
        if (ret != ESP_OK) {
            ESP_LOGW(TAG, "Failed to flip AC display orientation, continuing anyway");
        }

        // Initialize AC display with initial AC status
        ssd1306_clear_screen(s_display_ctx[DISPLAY_TYPE_AC].ssd1306_dev, 0x00);
        ssd1306_draw_string(s_display_ctx[DISPLAY_TYPE_AC].ssd1306_dev, 80, 0, (const uint8_t *)"Room AC", 12, 1);
        ssd1306_draw_string(s_display_ctx[DISPLAY_TYPE_AC].ssd1306_dev, 0, 0, (const uint8_t *)"Power: OFF", 12, 1);
        ssd1306_draw_string(s_display_ctx[DISPLAY_TYPE_AC].ssd1306_dev, 0, 12, (const uint8_t *)"Mode: OFF", 12, 1);
        ssd1306_draw_string(s_display_ctx[DISPLAY_TYPE_AC].ssd1306_dev, 0, 24, (const uint8_t *)"Temp: --.-C", 12, 1);
        ssd1306_refresh_gram(s_display_ctx[DISPLAY_TYPE_AC].ssd1306_dev);

        s_display_ctx[DISPLAY_TYPE_AC].initialized = true;
        ESP_LOGI(TAG, "AC display (0x%02X) initialized successfully", DISPLAY_AC_I2C_ADDRESS);
    }

    // Initialize Sensor display (0x3D)
    s_display_ctx[DISPLAY_TYPE_SENSOR].i2c_address = DISPLAY_SENSOR_I2C_ADDRESS;
    s_display_ctx[DISPLAY_TYPE_SENSOR].ssd1306_dev = ssd1306_create(DISPLAY_I2C_PORT, DISPLAY_SENSOR_I2C_ADDRESS);
    if (s_display_ctx[DISPLAY_TYPE_SENSOR].ssd1306_dev == NULL) {
        ESP_LOGW(TAG, "Failed to create Sensor SSD1306 device at 0x%02X - display not connected", DISPLAY_SENSOR_I2C_ADDRESS);
    } else {
        ret = ssd1306_init(s_display_ctx[DISPLAY_TYPE_SENSOR].ssd1306_dev);
        if (ret != ESP_OK) {
            ESP_LOGW(TAG, "Failed to initialize Sensor SSD1306 at 0x%02X: %s - display not connected", DISPLAY_SENSOR_I2C_ADDRESS, esp_err_to_name(ret));
            ssd1306_delete(s_display_ctx[DISPLAY_TYPE_SENSOR].ssd1306_dev);
            s_display_ctx[DISPLAY_TYPE_SENSOR].ssd1306_dev = NULL;
        } else {
            at_least_one_display_ok = true;
        }
    }

    // Complete Sensor display setup if initialization was successful
    if (s_display_ctx[DISPLAY_TYPE_SENSOR].ssd1306_dev != NULL) {
        // Flip Sensor display upside down (180 degrees)
        ret = ssd1306_flip_display_at_address(DISPLAY_SENSOR_I2C_ADDRESS, false);
        if (ret != ESP_OK) {
            ESP_LOGW(TAG, "Failed to flip Sensor display orientation, continuing anyway");
        }

        // Initialize Sensor display with welcome message
        ssd1306_clear_screen(s_display_ctx[DISPLAY_TYPE_SENSOR].ssd1306_dev, 0x00);
        ssd1306_draw_string(s_display_ctx[DISPLAY_TYPE_SENSOR].ssd1306_dev, 0, 0, (const uint8_t *)"SCD40 Sensor", 12, 1);
        ssd1306_draw_string(s_display_ctx[DISPLAY_TYPE_SENSOR].ssd1306_dev, 0, 12, (const uint8_t *)"Initializing...", 12, 1);
        ssd1306_refresh_gram(s_display_ctx[DISPLAY_TYPE_SENSOR].ssd1306_dev);

        s_display_ctx[DISPLAY_TYPE_SENSOR].initialized = true;
        ESP_LOGI(TAG, "Sensor display (0x%02X) initialized successfully", DISPLAY_SENSOR_I2C_ADDRESS);
    }

    // Log final status
    if (at_least_one_display_ok) {
        ESP_LOGI(TAG, "Dual display system partially initialized - AC: 0x%02X (%s), Sensor: 0x%02X (%s)",
                 DISPLAY_AC_I2C_ADDRESS, s_display_ctx[DISPLAY_TYPE_AC].initialized ? "OK" : "FAIL",
                 DISPLAY_SENSOR_I2C_ADDRESS, s_display_ctx[DISPLAY_TYPE_SENSOR].initialized ? "OK" : "FAIL");
        return ESP_OK;
    } else {
        ESP_LOGW(TAG, "No displays could be initialized - continuing without display support");
        return ESP_OK;  // Don't fail the entire system if displays are not connected
    }
}

app_display_handle_t app_display_get_handle(app_display_type_t type)
{
    if (type >= DISPLAY_TYPE_MAX || !s_display_ctx[type].initialized) {
        return NULL;
    }
    return (app_display_handle_t)&s_display_ctx[type];
}

app_display_handle_t app_display_init(void)
{
    // Legacy function - initialize only AC display for backward compatibility
    esp_err_t ret = init_i2c_if_needed();
    if (ret != ESP_OK) {
        return NULL;
    }

    // Initialize AC display (0x78) only
    s_display_ctx[DISPLAY_TYPE_AC].i2c_address = DISPLAY_AC_I2C_ADDRESS;
    s_display_ctx[DISPLAY_TYPE_AC].ssd1306_dev = ssd1306_create(DISPLAY_I2C_PORT, DISPLAY_AC_I2C_ADDRESS);
    if (s_display_ctx[DISPLAY_TYPE_AC].ssd1306_dev == NULL) {
        ESP_LOGE(TAG, "Failed to create SSD1306 device");
        return NULL;
    }

    ret = ssd1306_init(s_display_ctx[DISPLAY_TYPE_AC].ssd1306_dev);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to initialize SSD1306: %s", esp_err_to_name(ret));
        ssd1306_delete(s_display_ctx[DISPLAY_TYPE_AC].ssd1306_dev);
        return NULL;
    }

    // Flip display upside down (180 degrees)
    ret = ssd1306_flip_display_at_address(DISPLAY_AC_I2C_ADDRESS, true);
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "Failed to flip display orientation, continuing anyway");
    }

    // Clear display and show initial AC status
    ssd1306_clear_screen(s_display_ctx[DISPLAY_TYPE_AC].ssd1306_dev, 0x00);
    ssd1306_draw_string(s_display_ctx[DISPLAY_TYPE_AC].ssd1306_dev, 80, 0, (const uint8_t *)"Room AC", 12, 1);
    ssd1306_draw_string(s_display_ctx[DISPLAY_TYPE_AC].ssd1306_dev, 0, 0, (const uint8_t *)"Power: OFF", 12, 1);
    ssd1306_draw_string(s_display_ctx[DISPLAY_TYPE_AC].ssd1306_dev, 0, 12, (const uint8_t *)"Mode: OFF", 12, 1);
    ssd1306_draw_string(s_display_ctx[DISPLAY_TYPE_AC].ssd1306_dev, 0, 24, (const uint8_t *)"Temp: --.-C", 12, 1);
    ssd1306_refresh_gram(s_display_ctx[DISPLAY_TYPE_AC].ssd1306_dev);

    s_display_ctx[DISPLAY_TYPE_AC].initialized = true;
    ESP_LOGI(TAG, "Display initialized successfully");

    return (app_display_handle_t)&s_display_ctx[DISPLAY_TYPE_AC];
}

esp_err_t app_display_update_ac_state(app_display_handle_t handle, const ac_display_state_t *state)
{
    if (handle == NULL || state == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    display_context_t *ctx = (display_context_t *)handle;
    char line_buf[32];

    // Clear screen
    ssd1306_clear_screen(ctx->ssd1306_dev, 0x00);

    // Title - moved to upper right (128-width, "Room AC" is about 7*6=42 pixels, so start at ~80)
    ssd1306_draw_string(ctx->ssd1306_dev, 80, 0, (const uint8_t *)"Room AC", 12, 1);

    // Power status - moved up to top left
    snprintf(line_buf, sizeof(line_buf), "Power: %s", state->power_on ? "ON" : "OFF");
    ssd1306_draw_string(ctx->ssd1306_dev, 0, 0, (const uint8_t *)line_buf, 12, 1);

    if (state->power_on) {
        // System mode - moved up one row
        snprintf(line_buf, sizeof(line_buf), "Mode: %s", get_system_mode_string(state->system_mode));
        ssd1306_draw_string(ctx->ssd1306_dev, 0, 12, (const uint8_t *)line_buf, 12, 1);

        // Temperature information
        float current_temp = state->local_temperature / 100.0f;
        float target_temp = 0;

        // Temperature - current temperature
        snprintf(line_buf, sizeof(line_buf), "Temp: %.1fC", current_temp);
        ssd1306_draw_string(ctx->ssd1306_dev, 0, 24, (const uint8_t *)line_buf, 12, 1);

        // Show setpoint(s) based on system mode
        switch (state->system_mode) {
            case 1: // Auto mode - show BOTH cooling and heating setpoints on same line
                {
                    float cool_temp = state->cooling_setpoint / 100.0f;
                    float heat_temp = state->heating_setpoint / 100.0f;
                    snprintf(line_buf, sizeof(line_buf), "Set: %.1f-%.1fC", heat_temp, cool_temp);
                    ssd1306_draw_string(ctx->ssd1306_dev, 0, 36, (const uint8_t *)line_buf, 12, 1);

                    // Show fan info on line 48
                    if (state->fan_percent > 0) {
                        if (state->fan_mode != 0) {
                            snprintf(line_buf, sizeof(line_buf), "Fan: %s %d%%", get_fan_mode_string(state->fan_mode), state->fan_percent);
                        } else {
                            snprintf(line_buf, sizeof(line_buf), "Fan: ON %d%%", state->fan_percent);
                        }
                        ssd1306_draw_string(ctx->ssd1306_dev, 0, 48, (const uint8_t *)line_buf, 12, 1);
                    } else if (state->fan_mode != 0) {
                        snprintf(line_buf, sizeof(line_buf), "Fan: %s", get_fan_mode_string(state->fan_mode));
                        ssd1306_draw_string(ctx->ssd1306_dev, 0, 48, (const uint8_t *)line_buf, 12, 1);
                    } else {
                        ssd1306_draw_string(ctx->ssd1306_dev, 0, 48, (const uint8_t *)"Fan: OFF", 12, 1);
                    }
                }
                break;
            case 3: // Cool mode
            case 6: // Precooling
                target_temp = state->cooling_setpoint / 100.0f;
                snprintf(line_buf, sizeof(line_buf), "Set: %.1fC", target_temp);
                ssd1306_draw_string(ctx->ssd1306_dev, 0, 36, (const uint8_t *)line_buf, 12, 1);

                // Show fan info on line 48
                if (state->fan_percent > 0) {
                    if (state->fan_mode != 0) {
                        snprintf(line_buf, sizeof(line_buf), "Fan: %s %d%%", get_fan_mode_string(state->fan_mode), state->fan_percent);
                    } else {
                        snprintf(line_buf, sizeof(line_buf), "Fan: ON %d%%", state->fan_percent);
                    }
                    ssd1306_draw_string(ctx->ssd1306_dev, 0, 48, (const uint8_t *)line_buf, 12, 1);
                } else if (state->fan_mode != 0) {
                    snprintf(line_buf, sizeof(line_buf), "Fan: %s", get_fan_mode_string(state->fan_mode));
                    ssd1306_draw_string(ctx->ssd1306_dev, 0, 48, (const uint8_t *)line_buf, 12, 1);
                } else {
                    ssd1306_draw_string(ctx->ssd1306_dev, 0, 48, (const uint8_t *)"Fan: OFF", 12, 1);
                }
                break;
            case 4: // Heat mode
            case 5: // Emergency Heat
                target_temp = state->heating_setpoint / 100.0f;
                snprintf(line_buf, sizeof(line_buf), "Set: %.1fC", target_temp);
                ssd1306_draw_string(ctx->ssd1306_dev, 0, 36, (const uint8_t *)line_buf, 12, 1);

                // Show fan info on line 48
                if (state->fan_percent > 0) {
                    if (state->fan_mode != 0) {
                        snprintf(line_buf, sizeof(line_buf), "Fan: %s %d%%", get_fan_mode_string(state->fan_mode), state->fan_percent);
                    } else {
                        snprintf(line_buf, sizeof(line_buf), "Fan: ON %d%%", state->fan_percent);
                    }
                    ssd1306_draw_string(ctx->ssd1306_dev, 0, 48, (const uint8_t *)line_buf, 12, 1);
                } else if (state->fan_mode != 0) {
                    snprintf(line_buf, sizeof(line_buf), "Fan: %s", get_fan_mode_string(state->fan_mode));
                    ssd1306_draw_string(ctx->ssd1306_dev, 0, 48, (const uint8_t *)line_buf, 12, 1);
                } else {
                    ssd1306_draw_string(ctx->ssd1306_dev, 0, 48, (const uint8_t *)"Fan: OFF", 12, 1);
                }
                break;
            case 0: // Off mode
            case 7: // Fan Only mode
            case 8: // Dry mode
            case 9: // Sleep mode
                // For modes without temperature setpoints, show mode-specific info
                {
                    const char* mode_info = "";
                    switch (state->system_mode) {
                        case 7: mode_info = "Fan Only"; break;
                        case 8: mode_info = "Dehumidify"; break;
                        case 9: mode_info = "Sleep Mode"; break;
                        default: mode_info = ""; break;
                    }
                    if (strlen(mode_info) > 0) {
                        ssd1306_draw_string(ctx->ssd1306_dev, 0, 36, (const uint8_t *)mode_info, 12, 1);
                    }

                    // Show fan info on line 48
                    if (state->fan_percent > 0) {
                        if (state->fan_mode != 0) {
                            snprintf(line_buf, sizeof(line_buf), "Fan: %s %d%%", get_fan_mode_string(state->fan_mode), state->fan_percent);
                        } else {
                            snprintf(line_buf, sizeof(line_buf), "Fan: ON %d%%", state->fan_percent);
                        }
                        ssd1306_draw_string(ctx->ssd1306_dev, 0, 48, (const uint8_t *)line_buf, 12, 1);
                    } else if (state->fan_mode != 0) {
                        snprintf(line_buf, sizeof(line_buf), "Fan: %s", get_fan_mode_string(state->fan_mode));
                        ssd1306_draw_string(ctx->ssd1306_dev, 0, 48, (const uint8_t *)line_buf, 12, 1);
                    } else {
                        ssd1306_draw_string(ctx->ssd1306_dev, 0, 48, (const uint8_t *)"Fan: OFF", 12, 1);
                    }
                }
                break;
            default:
                // Unknown mode - show fan info
                if (state->fan_percent > 0) {
                    if (state->fan_mode != 0) {
                        snprintf(line_buf, sizeof(line_buf), "Fan: %s %d%%", get_fan_mode_string(state->fan_mode), state->fan_percent);
                    } else {
                        snprintf(line_buf, sizeof(line_buf), "Fan: ON %d%%", state->fan_percent);
                    }
                    ssd1306_draw_string(ctx->ssd1306_dev, 0, 48, (const uint8_t *)line_buf, 12, 1);
                } else if (state->fan_mode != 0) {
                    snprintf(line_buf, sizeof(line_buf), "Fan: %s", get_fan_mode_string(state->fan_mode));
                    ssd1306_draw_string(ctx->ssd1306_dev, 0, 48, (const uint8_t *)line_buf, 12, 1);
                } else {
                    ssd1306_draw_string(ctx->ssd1306_dev, 0, 48, (const uint8_t *)"Fan: OFF", 12, 1);
                }
                break;
        }
    } else {
        // When power is off, show standby message and fan status
        ssd1306_draw_string(ctx->ssd1306_dev, 0, 24, (const uint8_t *)"Standby", 12, 1);
        ssd1306_draw_string(ctx->ssd1306_dev, 0, 48, (const uint8_t *)"Fan: OFF", 12, 1);
    }

    // Refresh display
    ssd1306_refresh_gram(ctx->ssd1306_dev);

    return ESP_OK;
}

esp_err_t app_display_show_device_info(app_display_handle_t handle, bool commissioned, uint16_t endpoint_id)
{
    if (handle == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    display_context_t *ctx = (display_context_t *)handle;
    char line_buf[32];

    // Clear screen
    ssd1306_clear_screen(ctx->ssd1306_dev, 0x00);

    // Title - using 12-pixel font for compact display
    ssd1306_draw_string(ctx->ssd1306_dev, 0, 0, (const uint8_t *)"Matter Device", 12, 1);

    // Device status
    snprintf(line_buf, sizeof(line_buf), "Status: %s", commissioned ? "Ready" : "Setup");
    ssd1306_draw_string(ctx->ssd1306_dev, 0, 12, (const uint8_t *)line_buf, 12, 1);

    // Endpoint ID
    snprintf(line_buf, sizeof(line_buf), "Endpoint: %d", endpoint_id);
    ssd1306_draw_string(ctx->ssd1306_dev, 0, 24, (const uint8_t *)line_buf, 12, 1);

    // Device type
    ssd1306_draw_string(ctx->ssd1306_dev, 0, 36, (const uint8_t *)"Type: Room AC", 12, 1);

    if (!commissioned) {
        ssd1306_draw_string(ctx->ssd1306_dev, 0, 48, (const uint8_t *)"Waiting for setup", 12, 1);
    }

    // Refresh display
    ssd1306_refresh_gram(ctx->ssd1306_dev);

    return ESP_OK;
}

esp_err_t app_display_set_flip(app_display_handle_t handle, bool flip)
{
    if (handle == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    display_context_t *ctx = (display_context_t *)handle;
    return ssd1306_flip_display_at_address(ctx->i2c_address, flip);
}

esp_err_t app_display_update_sensors(const void *measurement_ptr)
{
    const scd40_measurement_t *measurement = (const scd40_measurement_t *)measurement_ptr;
    if (!measurement || !s_display_ctx[DISPLAY_TYPE_SENSOR].initialized) {
        return ESP_ERR_INVALID_ARG;
    }

    display_context_t *ctx = &s_display_ctx[DISPLAY_TYPE_SENSOR];
    char line_buf[32];

    // Clear screen
    ssd1306_clear_screen(ctx->ssd1306_dev, 0x00);

    // Title - moved to upper right
    ssd1306_draw_string(ctx->ssd1306_dev, 70, 0, (const uint8_t *)"SCD40", 12, 1);

    // Temperature
    snprintf(line_buf, sizeof(line_buf), "Temp: %.1fC", measurement->temperature_c);
    ssd1306_draw_string(ctx->ssd1306_dev, 0, 12, (const uint8_t *)line_buf, 12, 1);

    // Humidity
    snprintf(line_buf, sizeof(line_buf), "Hum:  %.1f%%", measurement->humidity_rh);
    ssd1306_draw_string(ctx->ssd1306_dev, 0, 24, (const uint8_t *)line_buf, 12, 1);

    // CO2 concentration
    snprintf(line_buf, sizeof(line_buf), "CO2:  %d ppm", measurement->co2_ppm);
    ssd1306_draw_string(ctx->ssd1306_dev, 0, 36, (const uint8_t *)line_buf, 12, 1);

    // Air quality indication based on CO2 levels
    const char* air_quality;
    if (measurement->co2_ppm < 600) {
        air_quality = "Excellent";
    } else if (measurement->co2_ppm < 1000) {
        air_quality = "Good";
    } else if (measurement->co2_ppm < 1500) {
        air_quality = "Fair";
    } else if (measurement->co2_ppm < 2000) {
        air_quality = "Poor";
    } else {
        air_quality = "Bad";
    }

    snprintf(line_buf, sizeof(line_buf), "Air:  %s", air_quality);
    ssd1306_draw_string(ctx->ssd1306_dev, 0, 48, (const uint8_t *)line_buf, 12, 1);

    // Refresh display
    ssd1306_refresh_gram(ctx->ssd1306_dev);

    return ESP_OK;
}

esp_err_t app_display_update_ac_device_info(bool commissioned, uint16_t endpoint_id)
{
    if (!s_display_ctx[DISPLAY_TYPE_AC].initialized) {
        return ESP_ERR_INVALID_ARG;
    }

    display_context_t *ctx = &s_display_ctx[DISPLAY_TYPE_AC];
    char line_buf[32];

    // Clear screen
    ssd1306_clear_screen(ctx->ssd1306_dev, 0x00);

    // Title - using 12-pixel font for compact display
    ssd1306_draw_string(ctx->ssd1306_dev, 0, 0, (const uint8_t *)"Matter Device", 12, 1);

    // Device status
    snprintf(line_buf, sizeof(line_buf), "Status: %s", commissioned ? "Ready" : "Setup");
    ssd1306_draw_string(ctx->ssd1306_dev, 0, 12, (const uint8_t *)line_buf, 12, 1);

    // Endpoint ID
    snprintf(line_buf, sizeof(line_buf), "Endpoint: %d", endpoint_id);
    ssd1306_draw_string(ctx->ssd1306_dev, 0, 24, (const uint8_t *)line_buf, 12, 1);

    // Device type
    ssd1306_draw_string(ctx->ssd1306_dev, 0, 36, (const uint8_t *)"Type: Room AC", 12, 1);

    if (!commissioned) {
        ssd1306_draw_string(ctx->ssd1306_dev, 0, 48, (const uint8_t *)"Waiting for setup", 12, 1);
    }

    // Refresh display
    ssd1306_refresh_gram(ctx->ssd1306_dev);

    return ESP_OK;
}
