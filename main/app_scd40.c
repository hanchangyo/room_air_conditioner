/*
 * SCD40 Sensor Driver Implementation
 * Sensirion SCD40 Temperature, Humidity, and CO2 sensor
 */

#include "app_scd40.h"
#include <esp_log.h>
#include <esp_timer.h>
#include <string.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

static const char *TAG = "scd40";

/* SCD40 Context Structure */
typedef struct {
    i2c_port_t i2c_port;
    bool initialized;
    bool periodic_measurement_started;
} scd40_context_t;

/* CRC8 calculation for SCD40 communication */
static uint8_t scd40_calculate_crc(const uint8_t *data, size_t len) {
    uint8_t crc = 0xFF;
    for (size_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (uint8_t bit = 8; bit > 0; --bit) {
            if (crc & 0x80) {
                crc = (crc << 1) ^ 0x31;
            } else {
                crc = (crc << 1);
            }
        }
    }
    return crc;
}

/* Send command to SCD40 */
static esp_err_t scd40_send_command(scd40_context_t *ctx, uint16_t command) {
    uint8_t cmd_buf[2];
    cmd_buf[0] = (command >> 8) & 0xFF;
    cmd_buf[1] = command & 0xFF;

    return i2c_master_write_to_device(ctx->i2c_port, SCD40_I2C_ADDRESS, cmd_buf, 2,
                                     pdMS_TO_TICKS(SCD40_I2C_TIMEOUT_MS));
}

/* Send command with data to SCD40 */
static esp_err_t scd40_send_command_with_data(scd40_context_t *ctx, uint16_t command, uint16_t data) {
    uint8_t cmd_buf[5];
    cmd_buf[0] = (command >> 8) & 0xFF;
    cmd_buf[1] = command & 0xFF;
    cmd_buf[2] = (data >> 8) & 0xFF;
    cmd_buf[3] = data & 0xFF;
    cmd_buf[4] = scd40_calculate_crc(&cmd_buf[2], 2);

    return i2c_master_write_to_device(ctx->i2c_port, SCD40_I2C_ADDRESS, cmd_buf, 5,
                                     pdMS_TO_TICKS(SCD40_I2C_TIMEOUT_MS));
}

/* Read data from SCD40 */
static esp_err_t scd40_read_data(scd40_context_t *ctx, uint8_t *data, size_t len) {
    return i2c_master_read_from_device(ctx->i2c_port, SCD40_I2C_ADDRESS, data, len,
                                      pdMS_TO_TICKS(SCD40_I2C_TIMEOUT_MS));
}

scd40_handle_t scd40_init(void) {
    scd40_context_t *ctx = calloc(1, sizeof(scd40_context_t));
    if (!ctx) {
        ESP_LOGE(TAG, "Failed to allocate memory for SCD40 context");
        return NULL;
    }

    ctx->i2c_port = SCD40_I2C_PORT;
    ctx->initialized = true;
    ctx->periodic_measurement_started = false;

    ESP_LOGI(TAG, "SCD40 sensor initialized");
    return (scd40_handle_t)ctx;
}

esp_err_t scd40_start_periodic_measurement(scd40_handle_t handle) {
    if (!handle) {
        return ESP_ERR_INVALID_ARG;
    }

    scd40_context_t *ctx = (scd40_context_t *)handle;

    esp_err_t ret = scd40_send_command(ctx, SCD40_CMD_START_PERIODIC_MEASUREMENT);
    if (ret == ESP_OK) {
        ctx->periodic_measurement_started = true;
        ESP_LOGI(TAG, "Started periodic measurement");
        // Wait for first measurement to be ready (5 seconds)
        vTaskDelay(pdMS_TO_TICKS(5000));
    } else {
        ESP_LOGE(TAG, "Failed to start periodic measurement: %s", esp_err_to_name(ret));
    }

    return ret;
}

esp_err_t scd40_stop_periodic_measurement(scd40_handle_t handle) {
    if (!handle) {
        return ESP_ERR_INVALID_ARG;
    }

    scd40_context_t *ctx = (scd40_context_t *)handle;

    esp_err_t ret = scd40_send_command(ctx, SCD40_CMD_STOP_PERIODIC_MEASUREMENT);
    if (ret == ESP_OK) {
        ctx->periodic_measurement_started = false;
        ESP_LOGI(TAG, "Stopped periodic measurement");
        // Wait for sensor to stop
        vTaskDelay(pdMS_TO_TICKS(500));
    } else {
        ESP_LOGE(TAG, "Failed to stop periodic measurement: %s", esp_err_to_name(ret));
    }

    return ret;
}

esp_err_t scd40_get_data_ready_status(scd40_handle_t handle, bool *ready) {
    if (!handle || !ready) {
        return ESP_ERR_INVALID_ARG;
    }

    scd40_context_t *ctx = (scd40_context_t *)handle;

    esp_err_t ret = scd40_send_command(ctx, SCD40_CMD_GET_DATA_READY_STATUS);
    if (ret != ESP_OK) {
        return ret;
    }

    // Wait a bit for command to process
    vTaskDelay(pdMS_TO_TICKS(1));

    uint8_t response[3];
    ret = scd40_read_data(ctx, response, sizeof(response));
    if (ret != ESP_OK) {
        return ret;
    }

    // Verify CRC
    uint8_t expected_crc = scd40_calculate_crc(response, 2);
    if (response[2] != expected_crc) {
        ESP_LOGE(TAG, "CRC mismatch in data ready status");
        return ESP_ERR_INVALID_CRC;
    }

    uint16_t status = (response[0] << 8) | response[1];
    *ready = (status & 0x07FF) != 0;  // Lower 11 bits indicate data ready

    return ESP_OK;
}

esp_err_t scd40_read_measurement(scd40_handle_t handle, scd40_measurement_t *measurement) {
    if (!handle || !measurement) {
        return ESP_ERR_INVALID_ARG;
    }

    scd40_context_t *ctx = (scd40_context_t *)handle;

    // Send read measurement command
    esp_err_t ret = scd40_send_command(ctx, SCD40_CMD_READ_MEASUREMENT);
    if (ret != ESP_OK) {
        return ret;
    }

    // Wait a bit for command to process
    vTaskDelay(pdMS_TO_TICKS(1));

    // Read 9 bytes: 3 measurements, each with 2 data bytes + 1 CRC byte
    uint8_t response[9];
    ret = scd40_read_data(ctx, response, sizeof(response));
    if (ret != ESP_OK) {
        return ret;
    }

    // Verify CRCs for each measurement
    for (int i = 0; i < 3; i++) {
        uint8_t expected_crc = scd40_calculate_crc(&response[i * 3], 2);
        if (response[i * 3 + 2] != expected_crc) {
            ESP_LOGE(TAG, "CRC mismatch in measurement %d", i);
            return ESP_ERR_INVALID_CRC;
        }
    }

    // Parse measurements
    uint16_t co2_raw = (response[0] << 8) | response[1];
    uint16_t temp_raw = (response[3] << 8) | response[4];
    uint16_t hum_raw = (response[6] << 8) | response[7];

    // Convert to actual values
    measurement->co2_ppm = co2_raw;
    measurement->temperature_c = -45.0f + 175.0f * (float)temp_raw / 65536.0f;
    measurement->humidity_rh = 100.0f * (float)hum_raw / 65536.0f;
    measurement->data_ready = true;

    ESP_LOGD(TAG, "SCD40 measurement: CO2=%d ppm, Temp=%.1f°C, Humidity=%.1f%%",
             measurement->co2_ppm, measurement->temperature_c, measurement->humidity_rh);

    return ESP_OK;
}

esp_err_t scd40_deinit(scd40_handle_t handle) {
    if (!handle) {
        return ESP_ERR_INVALID_ARG;
    }

    scd40_context_t *ctx = (scd40_context_t *)handle;

    if (ctx->periodic_measurement_started) {
        scd40_stop_periodic_measurement(handle);
    }

    free(ctx);
    ESP_LOGI(TAG, "SCD40 sensor deinitialized");

    return ESP_OK;
}

