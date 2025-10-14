/*
   This example code is in the Public Domain (or CC0 licensed, at your option.)

   Unless required by applicable law or agreed to in writing, this
   software is distributed on an "AS IS" BASIS, WITHOUT WARRANTIES OR
   CONDITIONS OF ANY KIND, either express or implied.
*/

#pragma once

#include <esp_err.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Display configuration for XIAO ESP32C6 */
#define DISPLAY_I2C_SCL_GPIO    23
#define DISPLAY_I2C_SDA_GPIO    22
#define DISPLAY_I2C_PORT        I2C_NUM_0
#define DISPLAY_I2C_FREQ_HZ     400000

/** Display I2C addresses */
#define DISPLAY_AC_I2C_ADDRESS      0x3C    // Air conditioner status display (standard SSD1306)
#define DISPLAY_SENSOR_I2C_ADDRESS  0x3D    // Sensor data display (alternative SSD1306)

/** Display handle type */
typedef void *app_display_handle_t;

/** Display types for dual display system */
typedef enum {
    DISPLAY_TYPE_AC = 0,        // Air conditioner status display (0x3C)
    DISPLAY_TYPE_SENSOR = 1,    // Sensor data display (0x3D)
    DISPLAY_TYPE_MAX
} app_display_type_t;

/** Air conditioner state structure for display */
typedef struct {
    bool power_on;
    int16_t local_temperature;      // Current temperature in 0.01°C units
    int16_t cooling_setpoint;       // Target cooling temperature in 0.01°C units
    int16_t heating_setpoint;       // Target heating temperature in 0.01°C units
    uint8_t system_mode;            // Thermostat system mode (0=Off, 1=Auto, 3=Cool, 4=Heat)
    uint8_t fan_mode;               // Fan mode (0=Off, 1=Low, 2=Med, 3=High, 4=On, 5=Auto, 6=Smart)
    uint8_t fan_percent;            // Fan speed percentage (0-100)
} ac_display_state_t;

/** Initialize the dual display system
 *
 * This initializes both SSD1306 displays (AC status and sensor data).
 *
 * @return ESP_OK on success.
 * @return error in case of failure.
 */
esp_err_t app_display_init_dual(void);

/** Get display handle for specific display type
 *
 * @param[in] type Display type (AC or Sensor)
 *
 * @return Handle on success.
 * @return NULL in case of failure.
 */
app_display_handle_t app_display_get_handle(app_display_type_t type);

/** Initialize the display driver (legacy single display function)
 *
 * This initializes the SSD1306 display and shows the initial screen.
 *
 * @return Handle on success.
 * @return NULL in case of failure.
 */
app_display_handle_t app_display_init(void);

/** Update display with current air conditioner state
 *
 * This updates the display to show the current AC parameters.
 *
 * @param[in] handle Display handle from app_display_init()
 * @param[in] state Current AC state to display
 *
 * @return ESP_OK on success.
 * @return error in case of failure.
 */
esp_err_t app_display_update_ac_state(app_display_handle_t handle, const ac_display_state_t *state);

/** Show Matter device information on display
 *
 * This shows device info like commissioning status, endpoint ID, etc.
 *
 * @param[in] handle Display handle from app_display_init()
 * @param[in] commissioned Whether device is commissioned
 * @param[in] endpoint_id AC endpoint ID
 *
 * @return ESP_OK on success.
 * @return error in case of failure.
 */
esp_err_t app_display_show_device_info(app_display_handle_t handle, bool commissioned, uint16_t endpoint_id);

/** Flip the display orientation 180 degrees
 *
 * This allows changing the display orientation at runtime.
 *
 * @param[in] handle Display handle from app_display_init()
 * @param[in] flip true to flip display upside down, false for normal orientation
 *
 * @return ESP_OK on success.
 * @return error in case of failure.
 */
esp_err_t app_display_set_flip(app_display_handle_t handle, bool flip);

/**
 * @brief Update sensor display with SCD40 data
 *
 * This function updates the dedicated sensor display (0x7A) with SCD40 measurements.
 *
 * @param measurement Pointer to SCD40 measurement data
 * @return esp_err_t ESP_OK on success
 */
// Note: scd40_measurement_t is defined in app_scd40.h - include that header to use this function
esp_err_t app_display_update_sensors(const void *measurement);

/**
 * @brief Update AC display with device information
 *
 * This function updates the AC display (0x78) with device commissioning info.
 *
 * @param commissioned Whether device is commissioned
 * @param endpoint_id AC endpoint ID
 * @return esp_err_t ESP_OK on success
 */
esp_err_t app_display_update_ac_device_info(bool commissioned, uint16_t endpoint_id);

#ifdef __cplusplus
}
#endif
