/*
 * SCD40 Sensor Driver Header
 * Sensirion SCD40 Temperature, Humidity, and CO2 sensor
 */

#pragma once

#include <esp_err.h>
#include <driver/i2c.h>

#ifdef __cplusplus
extern "C" {
#endif

/* SCD40 I2C Configuration */
#define SCD40_I2C_ADDRESS           0x62
#define SCD40_I2C_PORT              I2C_NUM_0  // Same as display
#define SCD40_I2C_TIMEOUT_MS        1000

/* SCD40 Commands */
#define SCD40_CMD_START_PERIODIC_MEASUREMENT    0x21b1
#define SCD40_CMD_READ_MEASUREMENT              0xec05
#define SCD40_CMD_STOP_PERIODIC_MEASUREMENT     0x3f86
#define SCD40_CMD_SET_TEMPERATURE_OFFSET        0x241d
#define SCD40_CMD_GET_TEMPERATURE_OFFSET        0x2318
#define SCD40_CMD_SET_SENSOR_ALTITUDE           0x2427
#define SCD40_CMD_GET_SENSOR_ALTITUDE           0x2322
#define SCD40_CMD_PERFORM_FACTORY_RESET         0x3632
#define SCD40_CMD_REINIT                        0x3646
#define SCD40_CMD_MEASURE_SINGLE_SHOT           0x219d
#define SCD40_CMD_MEASURE_SINGLE_SHOT_RHT_ONLY  0x2196
#define SCD40_CMD_POWER_DOWN                    0x36e0
#define SCD40_CMD_WAKE_UP                       0x36f6
#define SCD40_CMD_GET_SERIAL_NUMBER             0x3682
#define SCD40_CMD_PERFORM_SELF_TEST             0x3639
#define SCD40_CMD_GET_DATA_READY_STATUS         0xe4b8

/* SCD40 Measurement Data Structure */
typedef struct {
    uint16_t co2_ppm;           // CO2 concentration in ppm
    float temperature_c;        // Temperature in degrees Celsius
    float humidity_rh;          // Relative humidity in %RH
    bool data_ready;            // True if new data is available
} scd40_measurement_t;

/* SCD40 Driver Handle */
typedef void* scd40_handle_t;

/**
 * @brief Initialize SCD40 sensor
 *
 * @return scd40_handle_t Handle to the SCD40 sensor instance, NULL on failure
 */
scd40_handle_t scd40_init(void);

/**
 * @brief Start periodic measurement mode
 *
 * @param handle SCD40 handle
 * @return esp_err_t ESP_OK on success
 */
esp_err_t scd40_start_periodic_measurement(scd40_handle_t handle);

/**
 * @brief Stop periodic measurement mode
 *
 * @param handle SCD40 handle
 * @return esp_err_t ESP_OK on success
 */
esp_err_t scd40_stop_periodic_measurement(scd40_handle_t handle);

/**
 * @brief Read measurement data from SCD40
 *
 * @param handle SCD40 handle
 * @param measurement Pointer to measurement structure to fill
 * @return esp_err_t ESP_OK on success
 */
esp_err_t scd40_read_measurement(scd40_handle_t handle, scd40_measurement_t *measurement);

/**
 * @brief Check if data is ready for reading
 *
 * @param handle SCD40 handle
 * @param ready Pointer to boolean to store result
 * @return esp_err_t ESP_OK on success
 */
esp_err_t scd40_get_data_ready_status(scd40_handle_t handle, bool *ready);

/**
 * @brief Deinitialize SCD40 sensor
 *
 * @param handle SCD40 handle
 * @return esp_err_t ESP_OK on success
 */
esp_err_t scd40_deinit(scd40_handle_t handle);

#ifdef __cplusplus
}
#endif

