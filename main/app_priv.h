/*
   This example code is in the Public Domain (or CC0 licensed, at your option.)

   Unless required by applicable law or agreed to in writing, this
   software is distributed on an "AS IS" BASIS, WITHOUT WARRANTIES OR
   CONDITIONS OF ANY KIND, either express or implied.
*/

#pragma once

#include <esp_err.h>
#include <esp_matter.h>

#if CHIP_DEVICE_CONFIG_ENABLE_THREAD
#include "esp_openthread_types.h"
#endif

/** Default attribute values used during initialization */
#define DEFAULT_POWER false

/* Thermostat cluster defaults */
#define DEFAULT_LOCAL_TEMPERATURE 2200  // 22.00°C (in 0.01°C units)
#define DEFAULT_LOCAL_TEMPERATURE_CALIBRATION -25 // -2.50°C (in 0.1°C units)
#define DEFAULT_OCCUPIED_COOLING_SETPOINT 2600 // 26.00°C
#define DEFAULT_OCCUPIED_HEATING_SETPOINT 2000  // 20.00°C
#define DEFAULT_SYSTEM_MODE 3  // Cooling mode
#define DEFAULT_CONTROL_SEQUENCE_OF_OPERATION 4  // Cooling and Heating

/* Fan Control cluster defaults */
#define DEFAULT_FAN_MODE 0  // Off
#define DEFAULT_FAN_MODE_SEQUENCE 2  // Low/Med/High
#define DEFAULT_PERCENT_SETTING 50  // 50% fan speed
#define DEFAULT_PERCENT_CURRENT 50  // 50% current fan speed

/* LED configuration for identification */
#define IDENTIFY_LED_GPIO GPIO_NUM_15  // Xiao ESP32C6 user LED
#define IDENTIFY_BLINK_PERIOD_MS 500   // Blink period in milliseconds

/* Button GPIO configuration */
#define BUTTON_GPIO_ON_OFF GPIO_NUM_21     // On/Off toggle button
#define BUTTON_GPIO_COOL_MODE GPIO_NUM_0   // Cooling mode button
#define BUTTON_GPIO_HEAT_MODE GPIO_NUM_2   // Heating mode button
#define BUTTON_GPIO_AUTO_MODE GPIO_NUM_16   // Auto mode button

/* Thermostat System Mode values (from Matter Thermostat cluster spec) */
#define THERMOSTAT_SYSTEM_MODE_OFF 0
#define THERMOSTAT_SYSTEM_MODE_AUTO 1
#define THERMOSTAT_SYSTEM_MODE_COOL 3
#define THERMOSTAT_SYSTEM_MODE_HEAT 4

/* Relative Humidity Measurement cluster defaults */
#define DEFAULT_RELATIVE_HUMIDITY 5000  // 50% in 0.01% units

// Dead front state tracking
extern bool is_dead_front_state;
extern bool setting_best_effort_values;

typedef void *app_driver_handle_t;

/** Initialize the room_air_conditioner driver
 *
 * This initializes the room_air_conditioner driver associated with the selected board.
 *
 * @return Handle on success.
 * @return NULL in case of failure.
 */
app_driver_handle_t app_driver_room_air_conditioner_init();

/** Initialize the button driver
 *
 * This initializes the button driver associated with the selected board.
 *
 * @return Handle on success.
 * @return NULL in case of failure.
 */
app_driver_handle_t app_driver_button_init();

/** Driver Update
 *
 * This API should be called to update the driver for the attribute being updated.
 * This is usually called from the common `app_attribute_update_cb()`.
 *
 * @param[in] endpoint_id Endpoint ID of the attribute.
 * @param[in] cluster_id Cluster ID of the attribute.
 * @param[in] attribute_id Attribute ID of the attribute.
 * @param[in] val Pointer to `esp_matter_attr_val_t`. Use appropriate elements as per the value type.
 *
 * @return ESP_OK on success.
 * @return error in case of failure.
 */
esp_err_t app_driver_attribute_update(app_driver_handle_t driver_handle, uint16_t endpoint_id, uint32_t cluster_id,
                                      uint32_t attribute_id, esp_matter_attr_val_t *val);

/** Set defaults for room_air_conditioner driver
 *
 * Set the attribute drivers to their default values from the created data model.
 *
 * @param[in] endpoint_id Endpoint ID of the driver.
 *
 * @return ESP_OK on success.
 * @return error in case of failure.
 */
esp_err_t app_driver_room_air_conditioner_set_defaults(uint16_t endpoint_id);

/** Initialize the display driver
 *
 * This initializes the display driver associated with the selected board.
 *
 * @return Handle on success.
 * @return NULL in case of failure.
 */
app_driver_handle_t app_driver_display_init();

/** Update display with device info
 *
 * This API should be called to show device commissioning information.
 *
 * @param[in] commissioned Whether device is commissioned to Matter network.
 * @param[in] endpoint_id Endpoint ID of the device.
 *
 * @return ESP_OK on success.
 * @return error in case of failure.
 */
esp_err_t app_driver_display_show_device_info(bool commissioned, uint16_t endpoint_id);

/** Update display with current AC state
 *
 * This API should be called to update the display with current AC status.
 *
 * @param[in] endpoint_id Endpoint ID of the AC device.
 *
 * @return ESP_OK on success.
 * @return error in case of failure.
 */
esp_err_t app_driver_display_update_ac_state(uint16_t endpoint_id);

/** Update display with current AC state including temperature
 *
 * This API should be called to update the display with current AC status and local temperature.
 *
 * @param[in] endpoint_id Endpoint ID of the AC device.
 * @param[in] local_temperature Local temperature in 0.01°C units (e.g., 2500 = 25.00°C)
 *
 * @return ESP_OK on success.
 * @return error in case of failure.
 */
esp_err_t app_driver_display_update_ac_state_with_temp(uint16_t endpoint_id, int16_t local_temperature);

/** Flip display orientation
 *
 * This API can be called to flip the display upside down (180 degrees).
 *
 * @param[in] flip true to flip display upside down, false for normal orientation
 *
 * @return ESP_OK on success.
 * @return error in case of failure.
 */
esp_err_t app_driver_display_set_flip(bool flip);

/** Update display with sensor data
 *
 * This API can be called to update the display with sensor readings from SCD40.
 *
 * @param[in] measurement Pointer to SCD40 measurement data
 *
 * @return ESP_OK on success.
 * @return error in case of failure.
 */
#include <app_scd40.h>  // Include for scd40_measurement_t
esp_err_t app_driver_display_update_sensors(const scd40_measurement_t *measurement);

#if CHIP_DEVICE_CONFIG_ENABLE_THREAD
#define ESP_OPENTHREAD_DEFAULT_RADIO_CONFIG()                                           \
    {                                                                                   \
        .radio_mode = RADIO_MODE_NATIVE,                                                \
    }

#define ESP_OPENTHREAD_DEFAULT_HOST_CONFIG()                                            \
    {                                                                                   \
        .host_connection_mode = HOST_CONNECTION_MODE_NONE,                              \
    }

#define ESP_OPENTHREAD_DEFAULT_PORT_CONFIG()                                            \
    {                                                                                   \
        .storage_partition_name = "nvs", .netif_queue_size = 10, .task_queue_size = 10, \
    }
#endif
