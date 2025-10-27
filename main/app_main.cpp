/*
   This example code is in the Public Domain (or CC0 licensed, at your option.)

   Unless required by applicable law or agreed to in writing, this
   software is distributed on an "AS IS" BASIS, WITHOUT WARRANTIES OR
   CONDITIONS OF ANY KIND, either express or implied.
*/

#include <esp_err.h>
#include <esp_log.h>
#include <nvs_flash.h>

#include <esp_matter.h>
#include <esp_matter_console.h>
#include <esp_matter_ota.h>
#include <esp_console.h>

#include <common_macros.h>
#include <app_priv.h>
#include <app_reset.h>
#include <app_scd40.h>

#include <driver/gpio.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/timers.h>

#if CHIP_DEVICE_CONFIG_ENABLE_THREAD
#include <platform/ESP32/OpenthreadLauncher.h>
#endif

#include <app/server/CommissioningWindowManager.h>
#include <app/server/Server.h>

static const char *TAG = "app_main";

uint16_t room_air_conditioner_endpoint_id = 0;
uint16_t temperature_sensor_endpoint_id = 0;
uint16_t humidity_sensor_endpoint_id = 0;
uint16_t co2_sensor_endpoint_id = 0;

uint16_t temp_meas_cluster = 0;
uint16_t hum_meas_cluster = 0;

scd40_handle_t scd40_handle = NULL;

// Dead front state tracking
bool is_dead_front_state = false;
bool setting_best_effort_values = false;

// LED identification state
static TimerHandle_t identify_led_timer = NULL;
static bool identify_led_state = false;

using namespace esp_matter;
using namespace esp_matter::attribute;
using namespace esp_matter::endpoint;
using namespace esp_matter::cluster;
using namespace chip::app::Clusters;

constexpr auto k_timeout_seconds = 300;

/* Apply LocalTemperatureCalibration to raw temperature reading
 *
 * @param endpoint_id Endpoint ID of the thermostat
 * @param raw_temperature Raw temperature in 0.01°C units
 * @return Calibrated temperature in 0.01°C units
 */
static int16_t apply_temperature_calibration(uint16_t endpoint_id, int16_t raw_temperature)
{
    // Get LocalTemperatureCalibration attribute
    attribute_t *calibration_attr = attribute::get(endpoint_id,
                                                   Thermostat::Id,
                                                   Thermostat::Attributes::LocalTemperatureCalibration::Id);
    if (calibration_attr) {
        esp_matter_attr_val_t calibration_val = esp_matter_invalid(NULL);
        if (attribute::get_val(calibration_attr, &calibration_val) == ESP_OK) {
            int8_t calibration = calibration_val.val.i8;  // Calibration in 0.1°C units

            // Apply calibration: calibrated = raw + (calibration * 10)
            // calibration is in 0.1°C units, so multiply by 10 to convert to 0.01°C units
            int16_t calibrated_temperature = raw_temperature + (calibration * 10);

            ESP_LOGD(TAG, "Applied calibration: raw=%.2f°C, calibration=%.1f°C, result=%.2f°C",
                    raw_temperature / 100.0f, calibration / 10.0f, calibrated_temperature / 100.0f);

            return calibrated_temperature;
        }
    }

    // No calibration available, return raw temperature
    return raw_temperature;
}

/* Sensor reading task */
static void sensor_reading_task(void *pvParameters)
{
    scd40_measurement_t measurement;

    while (true) {
        // Wait 5 seconds between readings (SCD40 measurement interval)
        vTaskDelay(pdMS_TO_TICKS(5000));

        if (scd40_handle) {
            esp_err_t ret = scd40_read_measurement(scd40_handle, &measurement);
            if (ret == ESP_OK) {

                ESP_LOGI(TAG, "SCD40: Temp=%.2f°C, Humidity=%.2f%%, CO2=%d ppm",
                         measurement.temperature_c, measurement.humidity_rh, measurement.co2_ppm);

                // Update Temperature Measurement cluster on AC endpoint (if it exists)
                if (room_air_conditioner_endpoint_id != 0 && !is_dead_front_state) {
                    // Update LocalTemperature attribute in Thermostat cluster
                    int16_t raw_temp_celsius_x100;
                    if (ret == ESP_OK && measurement.temperature_c != 0.0) {
                        raw_temp_celsius_x100 = (int16_t)(measurement.temperature_c * 100);
                        ESP_LOGI(TAG, "Raw temperature from sensor: %.2f°C", measurement.temperature_c);
                    } else {
                        // Fallback to default if sensor not ready
                        raw_temp_celsius_x100 = DEFAULT_LOCAL_TEMPERATURE;
                        ESP_LOGW(TAG, "Sensor not ready, using default temperature: %.2f°C", DEFAULT_LOCAL_TEMPERATURE / 100.0f);
                    }

                    // Apply LocalTemperatureCalibration
                    int16_t calibrated_temp_celsius_x100 = apply_temperature_calibration(room_air_conditioner_endpoint_id, raw_temp_celsius_x100);

                    // Update attribute - now using ESP-Matter API since we removed MANAGED_INTERNALLY flag
                    esp_matter_attr_val_t val = esp_matter_nullable_int16(calibrated_temp_celsius_x100);
                    esp_err_t err = esp_matter::attribute::update(room_air_conditioner_endpoint_id,
                                                                  chip::app::Clusters::Thermostat::Id,
                                                                  chip::app::Clusters::Thermostat::Attributes::LocalTemperature::Id,
                                                                  &val);

                    if (err == ESP_OK) {
                        ESP_LOGI(TAG, "LocalTemperature updated: %.2f°C (raw: %.2f°C)",
                                calibrated_temp_celsius_x100 / 100.0f, raw_temp_celsius_x100 / 100.0f);
                    } else {
                        ESP_LOGE(TAG, "Failed to update LocalTemperature: 0x%02x", err);
                    }

                    // Check if Temperature Measurement cluster exists on this endpoint
                    attribute_t *temp_attr = attribute::get(room_air_conditioner_endpoint_id,
                                                           TemperatureMeasurement::Id,
                                                           TemperatureMeasurement::Attributes::MeasuredValue::Id);
                    if (temp_attr) {
                        // Get current value to initialize the correct type structure
                        esp_matter_attr_val_t temp_val = esp_matter_invalid(NULL);
                        attribute::get_val(temp_attr, &temp_val);

                        // Use the same calibrated temperature as LocalTemperature
                        temp_val.val.i16 = calibrated_temp_celsius_x100;

                        // Update the attribute
                        attribute::update(room_air_conditioner_endpoint_id,
                                        TemperatureMeasurement::Id,
                                        TemperatureMeasurement::Attributes::MeasuredValue::Id,
                                        &temp_val);
                        ESP_LOGI(TAG, "Temperature Measurement Cluster Updated to: %.2f°C", (float)temp_val.val.i16 / 100.0f);
                        // Update display with current temperature
                        app_driver_display_update_ac_state_with_temp(room_air_conditioner_endpoint_id, (float)temp_val.val.i16);
                    }
                    // Check if Humidity Measurement cluster exists on this endpoint
                    attribute_t *hum_attr = attribute::get(room_air_conditioner_endpoint_id,
                                                           RelativeHumidityMeasurement::Id,
                                                           RelativeHumidityMeasurement::Attributes::MeasuredValue::Id);
                    if (hum_attr) {
                        // Get current value to initialize the correct type structure
                        esp_matter_attr_val_t hum_val = esp_matter_invalid(NULL);
                        attribute::get_val(hum_attr, &hum_val);

                        // Convert float humidity to uint16_t (multiply by 100)
                        hum_val.val.u16 = static_cast<uint16_t>(measurement.humidity_rh * 100);

                        // Update the attribute
                        attribute::update(room_air_conditioner_endpoint_id,
                                        RelativeHumidityMeasurement::Id,
                                        RelativeHumidityMeasurement::Attributes::MeasuredValue::Id,
                                        &hum_val);
                        ESP_LOGI(TAG, "Humidity Measurement Cluster Updated to: %.1f%%", (float)hum_val.val.u16 / 100.0f);
                    }
                }

                // Update Temperature Measurement cluster on Temperature Sensor endpoint
                if (temperature_sensor_endpoint_id != 0) {
                    esp_matter_attr_val_t temp_val = esp_matter_nullable_int16((int16_t)(measurement.temperature_c * 100));
                    attribute::update(temperature_sensor_endpoint_id,
                                    TemperatureMeasurement::Id,
                                    TemperatureMeasurement::Attributes::MeasuredValue::Id,
                                    &temp_val);
                }

                // Update Humidity sensor attribute
                if (humidity_sensor_endpoint_id != 0) {
                    esp_matter_attr_val_t hum_val = esp_matter_nullable_uint16((uint16_t)(measurement.humidity_rh * 100));
                    attribute::update(humidity_sensor_endpoint_id,
                                    RelativeHumidityMeasurement::Id,
                                    RelativeHumidityMeasurement::Attributes::MeasuredValue::Id,
                                    &hum_val);
                }

            // Update display with measured sensor data
            app_driver_display_update_sensors(&measurement);

            } else {
                ESP_LOGE(TAG, "Failed to read SCD40 measurement: %s", esp_err_to_name(ret));
            }
        } else {
            // Provide simulated sensor data when SCD40 is not available
            static uint32_t sim_counter = 0;
            sim_counter++;

            measurement.temperature_c = 25.0f + (sim_counter % 10) * 0.5f; // 25.0-29.5°C
            measurement.humidity_rh = 50.0f + (sim_counter % 20) * 1.0f;   // 50-69% RH
            measurement.co2_ppm = 400 + (sim_counter % 300);               // 400-699 ppm

            ESP_LOGI(TAG, "SCD40 (Simulated): CO2=%d ppm, Temp=%.1f°C, Humidity=%.1f%%",
                     measurement.co2_ppm, measurement.temperature_c, measurement.humidity_rh);

            // Update Temperature sensor attribute
            if (temperature_sensor_endpoint_id != 0) {
                esp_matter_attr_val_t temp_val = esp_matter_nullable_int16((int16_t)(measurement.temperature_c * 100));
                attribute::update(temperature_sensor_endpoint_id,
                                TemperatureMeasurement::Id,
                                TemperatureMeasurement::Attributes::MeasuredValue::Id,
                                &temp_val);
            }

                    // Update display with AC state including simulated temperature
                    if (room_air_conditioner_endpoint_id != 0 && !is_dead_front_state) {
                        int16_t raw_temp_value = (int16_t)(measurement.temperature_c * 100);

                        // Apply LocalTemperatureCalibration to simulated data too
                        int16_t calibrated_temp_value = apply_temperature_calibration(room_air_conditioner_endpoint_id, raw_temp_value);

                        ESP_LOGI(TAG, "LocalTemperature (simulated): %.2f°C (raw: %.2f°C)",
                                calibrated_temp_value / 100.0f, raw_temp_value / 100.0f);

                        // Update display with current temperature
                        app_driver_display_update_ac_state_with_temp(room_air_conditioner_endpoint_id, calibrated_temp_value);
                    }

            // Update Humidity sensor attribute
            if (humidity_sensor_endpoint_id != 0) {
                esp_matter_attr_val_t hum_val = esp_matter_nullable_uint16((uint16_t)(measurement.humidity_rh * 100));
                attribute::update(humidity_sensor_endpoint_id,
                                RelativeHumidityMeasurement::Id,
                                RelativeHumidityMeasurement::Attributes::MeasuredValue::Id,
                                &hum_val);
            }

            // CO2 sensor removed for testing

            // Update display with simulated sensor data
            app_driver_display_update_sensors(&measurement);
        }
    }
}

/* LED identification timer callback */
static void identify_led_timer_callback(TimerHandle_t xTimer)
{
    // Toggle LED state
    identify_led_state = !identify_led_state;
    gpio_set_level(IDENTIFY_LED_GPIO, identify_led_state ? 1 : 0);
}

/* Initialize identification LED */
static void identify_led_init(void)
{
    // Configure GPIO for LED
    gpio_config_t io_conf = {};
    io_conf.intr_type = GPIO_INTR_DISABLE;
    io_conf.mode = GPIO_MODE_OUTPUT;
    io_conf.pin_bit_mask = (1ULL << IDENTIFY_LED_GPIO);
    io_conf.pull_down_en = GPIO_PULLDOWN_DISABLE;
    io_conf.pull_up_en = GPIO_PULLUP_DISABLE;
    gpio_config(&io_conf);

    // Set LED to off initially
    gpio_set_level(IDENTIFY_LED_GPIO, 0);
    identify_led_state = false;

    // Create timer for LED blinking
    identify_led_timer = xTimerCreate(
        "IdentifyLED",                          // Timer name
        pdMS_TO_TICKS(IDENTIFY_BLINK_PERIOD_MS), // Timer period
        pdTRUE,                                  // Auto-reload
        NULL,                                    // Timer ID (not used)
        identify_led_timer_callback              // Callback function
    );

    if (identify_led_timer == NULL) {
        ESP_LOGE(TAG, "Failed to create identification LED timer");
    } else {
        ESP_LOGI(TAG, "Identification LED initialized on GPIO %d", IDENTIFY_LED_GPIO);
    }
}

/* Start LED identification */
static void identify_led_start(void)
{
    if (identify_led_timer != NULL) {
        ESP_LOGI(TAG, "Starting LED identification");
        xTimerStart(identify_led_timer, 0);
    }
}

/* Stop LED identification */
static void identify_led_stop(void)
{
    if (identify_led_timer != NULL) {
        ESP_LOGI(TAG, "Stopping LED identification");
        xTimerStop(identify_led_timer, 0);
        // Turn off LED
        gpio_set_level(IDENTIFY_LED_GPIO, 0);
        identify_led_state = false;
    }
}

static void app_event_cb(const ChipDeviceEvent *event, intptr_t arg)
{
    switch (event->Type) {
    case chip::DeviceLayer::DeviceEventType::kInterfaceIpAddressChanged:
        ESP_LOGI(TAG, "Interface IP Address changed");
        break;

    case chip::DeviceLayer::DeviceEventType::kCommissioningComplete:
        ESP_LOGI(TAG, "Commissioning complete");
        break;

    case chip::DeviceLayer::DeviceEventType::kFailSafeTimerExpired:
        ESP_LOGI(TAG, "Commissioning failed, fail safe timer expired");
        break;

    case chip::DeviceLayer::DeviceEventType::kCommissioningSessionStarted:
        ESP_LOGI(TAG, "Commissioning session started");
        break;

    case chip::DeviceLayer::DeviceEventType::kCommissioningSessionStopped:
        ESP_LOGI(TAG, "Commissioning session stopped");
        break;

    case chip::DeviceLayer::DeviceEventType::kCommissioningWindowOpened:
        ESP_LOGI(TAG, "Commissioning window opened");
        break;

    case chip::DeviceLayer::DeviceEventType::kCommissioningWindowClosed:
        ESP_LOGI(TAG, "Commissioning window closed");
        break;

    case chip::DeviceLayer::DeviceEventType::kFabricRemoved:
        {
            ESP_LOGI(TAG, "Fabric removed successfully");
            if (chip::Server::GetInstance().GetFabricTable().FabricCount() == 0)
            {
                chip::CommissioningWindowManager & commissionMgr = chip::Server::GetInstance().GetCommissioningWindowManager();
                constexpr auto kTimeoutSeconds = chip::System::Clock::Seconds16(k_timeout_seconds);
                if (!commissionMgr.IsCommissioningWindowOpen())
                {
                    /* After removing last fabric, this example does not remove the Wi-Fi credentials
                     * and still has IP connectivity so, only advertising on DNS-SD.
                     */
                    CHIP_ERROR err = commissionMgr.OpenBasicCommissioningWindow(kTimeoutSeconds,
                                                    chip::CommissioningWindowAdvertisement::kDnssdOnly);
                    if (err != CHIP_NO_ERROR)
                    {
                        ESP_LOGE(TAG, "Failed to open commissioning window, err:%" CHIP_ERROR_FORMAT, err.Format());
                    }
                }
            }
        break;
        }

    case chip::DeviceLayer::DeviceEventType::kFabricWillBeRemoved:
        ESP_LOGI(TAG, "Fabric will be removed");
        break;

    case chip::DeviceLayer::DeviceEventType::kFabricUpdated:
        ESP_LOGI(TAG, "Fabric is updated");
        break;

    case chip::DeviceLayer::DeviceEventType::kFabricCommitted:
        ESP_LOGI(TAG, "Fabric is committed");
        break;
    default:
        break;
    }
}

// This callback is invoked when clients interact with the Identify Cluster.
// In the callback implementation, an endpoint can identify itself. (e.g., by flashing an LED or light).
static esp_err_t app_identification_cb(identification::callback_type_t type, uint16_t endpoint_id, uint8_t effect_id,
                                       uint8_t effect_variant, void *priv_data)
{
    ESP_LOGI(TAG, "Identification callback: type: %u, effect: %u, variant: %u", type, effect_id, effect_variant);

    switch (type) {
        case identification::callback_type_t::START:
            ESP_LOGI(TAG, "Identification started for endpoint %d", endpoint_id);
            identify_led_start();
            break;

        case identification::callback_type_t::STOP:
            ESP_LOGI(TAG, "Identification stopped for endpoint %d", endpoint_id);
            identify_led_stop();
            break;

        case identification::callback_type_t::EFFECT:
            ESP_LOGI(TAG, "Identification effect %d (variant %d) triggered for endpoint %d",
                     effect_id, effect_variant, endpoint_id);
            // For effects, blink the LED for a specific duration based on the effect
            // You can customize this based on different effect_id values
            identify_led_start();
            break;

        default:
            ESP_LOGW(TAG, "Unknown identification callback type: %u", type);
            break;
    }

    return ESP_OK;
}

/* Handle dead front state changes and set best effort values */
static void handle_dead_front_state_change(uint16_t endpoint_id, bool new_dead_front_state)
{
    if (is_dead_front_state == new_dead_front_state) {
        return; // No change
    }

    ESP_LOGI(TAG, "Dead front state changing to: %s", new_dead_front_state ? "ON" : "OFF");

    if (new_dead_front_state) {
        // Set best effort values BEFORE setting dead front state to avoid rejection
        ESP_LOGI(TAG, "Setting best effort values for dead front state");
        setting_best_effort_values = true;

        // Set LocalTemperature to null in Thermostat cluster
        esp_matter_attr_val_t null_temp = esp_matter_nullable_int16(0);
        null_temp.val.i16 = 0x8000; // Null value for int16
        attribute::update(endpoint_id,
                         Thermostat::Id,
                         Thermostat::Attributes::LocalTemperature::Id,
                         &null_temp);

        // Set MeasuredValue to null in Temperature Measurement cluster
        esp_matter_attr_val_t null_meas_temp = esp_matter_nullable_int16(0);
        null_meas_temp.val.i16 = 0x8000; // Null value for int16
        attribute::update(endpoint_id,
                         TemperatureMeasurement::Id,
                         TemperatureMeasurement::Attributes::MeasuredValue::Id,
                         &null_meas_temp);

        // Set MeasuredValue to null in Relative Humidity Measurement cluster
        esp_matter_attr_val_t null_meas_hum = esp_matter_nullable_uint16(0);
        null_meas_hum.val.u16 = 0xFFFF; // Null value for uint16
        attribute::update(endpoint_id,
                         RelativeHumidityMeasurement::Id,
                         RelativeHumidityMeasurement::Attributes::MeasuredValue::Id,
                         &null_meas_hum);

        // Set Fan Control attributes to null
        esp_matter_attr_val_t null_fan_speed = esp_matter_nullable_uint8(0);
        null_fan_speed.val.u8 = 0xFF; // Null value for uint8
        attribute::update(endpoint_id,
                         FanControl::Id,
                         FanControl::Attributes::SpeedSetting::Id,
                         &null_fan_speed);

        esp_matter_attr_val_t null_fan_percent = esp_matter_nullable_uint8(0);
        null_fan_percent.val.u8 = 0xFF; // Null value for uint8
        attribute::update(endpoint_id,
                         FanControl::Id,
                         FanControl::Attributes::PercentSetting::Id,
                         &null_fan_percent);

        ESP_LOGI(TAG, "Best effort values set for dead front state");
        setting_best_effort_values = false;
    }

    // Now set the dead front state
    is_dead_front_state = new_dead_front_state;
    ESP_LOGI(TAG, "Dead front state changed to: %s", is_dead_front_state ? "ON" : "OFF");

    if (!is_dead_front_state) {
        // Restore normal operation - sensor readings will resume
        ESP_LOGI(TAG, "Exiting dead front state, normal operation resumed");
    }
}

// Fan control mapping functions according to Matter specification
static uint8_t percent_to_fan_mode(uint8_t percent)
{
    // Mapping according to specification: Off(0), Low(1-33), Medium(34-66), High(67-100)
    if (percent == 0) return 0;  // Off
    if (percent >= 1 && percent <= 33) return 1;  // Low
    if (percent >= 34 && percent <= 66) return 2;  // Medium
    if (percent >= 67 && percent <= 100) return 3;  // High
    return 0;  // Default to Off for invalid values
}

static uint8_t fan_mode_to_percent_range(uint8_t fan_mode)
{
    // Return middle value of the range for each fan mode
    switch (fan_mode) {
        case 0: return 0;    // Off
        case 1: return 17;   // Low (middle of 1-33)
        case 2: return 50;   // Medium (middle of 34-66)
        case 3: return 84;   // High (middle of 67-100)
        case 5: return 0xFF; // Auto (null value)
        default: return 0;   // Default to Off
    }
}

static uint8_t speed_to_percent(uint8_t speed, uint8_t speed_max)
{
    // Formula: percent = floor(speed / SpeedMax * 100)
    if (speed_max == 0) return 0;
    return (uint8_t)((speed * 100) / speed_max);
}

static uint8_t percent_to_speed(uint8_t percent, uint8_t speed_max)
{
    // Formula: speed = ceil(SpeedMax * (percent * 0.01))
    if (percent == 0) return 0;
    return (uint8_t)((percent * speed_max + 99) / 100);  // Ceiling division
}

static esp_err_t handle_fan_mode_update(uint16_t endpoint_id, esp_matter_attr_val_t *val)
{
    uint8_t fan_mode = val->val.u8;
    ESP_LOGI(TAG, "Fan mode changed to: %d", fan_mode);

    // Get fan control cluster
    cluster_t *fan_cluster = cluster::get(endpoint::get(endpoint_id), FanControl::Id);
    if (!fan_cluster) {
        ESP_LOGE(TAG, "Failed to get fan control cluster");
        return ESP_ERR_INVALID_ARG;
    }

    esp_matter_attr_val_t new_val = esp_matter_invalid(NULL);

    switch (fan_mode) {
        case 0: // Off
            // Set PercentSetting and SpeedSetting to 0
            new_val = esp_matter_nullable_uint8((uint8_t)0);
            attribute::update(endpoint_id, FanControl::Id, FanControl::Attributes::PercentSetting::Id, &new_val);
            new_val = esp_matter_uint8(0);
            attribute::update(endpoint_id, FanControl::Id, FanControl::Attributes::PercentCurrent::Id, &new_val);

            new_val = esp_matter_nullable_uint8((uint8_t)0);
            attribute::update(endpoint_id, FanControl::Id, FanControl::Attributes::SpeedSetting::Id, &new_val);
            new_val = esp_matter_uint8(0);
            attribute::update(endpoint_id, FanControl::Id, FanControl::Attributes::SpeedCurrent::Id, &new_val);
            break;

        case 5: // Auto
            // Set PercentSetting and SpeedSetting to null
            new_val = esp_matter_nullable_uint8(0);
            new_val.val.u8 = 0xFF; // Null value
            attribute::update(endpoint_id, FanControl::Id, FanControl::Attributes::PercentSetting::Id, &new_val);
            attribute::update(endpoint_id, FanControl::Id, FanControl::Attributes::SpeedSetting::Id, &new_val);
            break;

        case 1: // Low
        case 2: // Medium
        case 3: // High
            {
                // Set PercentSetting to appropriate range
                uint8_t percent = fan_mode_to_percent_range(fan_mode);
                new_val = esp_matter_nullable_uint8(percent);
                attribute::update(endpoint_id, FanControl::Id, FanControl::Attributes::PercentSetting::Id, &new_val);

                // Set SpeedSetting based on percent
                uint8_t speed = percent_to_speed(percent, 10); // SpeedMax = 10
                new_val = esp_matter_nullable_uint8(speed);
                attribute::update(endpoint_id, FanControl::Id, FanControl::Attributes::SpeedSetting::Id, &new_val);
            }
            break;

        case 4: // On - map to High
            val->val.u8 = 3; // High
            return handle_fan_mode_update(endpoint_id, val);

        default:
            ESP_LOGW(TAG, "Unsupported fan mode: %d", fan_mode);
            return ESP_ERR_INVALID_ARG;
    }

    return ESP_OK;
}

static esp_err_t handle_percent_setting_update(uint16_t endpoint_id, esp_matter_attr_val_t *val)
{
    uint8_t percent = val->val.u8;

    // Check if value is null (0xFF) - in Auto mode, PercentSetting is null
    if (percent == 0xFF) {
        ESP_LOGI(TAG, "Percent setting set to null (Auto mode)");
        // Don't update FanMode in Auto mode - it stays as Auto
        return ESP_OK;
    }

    ESP_LOGI(TAG, "Percent setting changed to: %d%%", percent);

    // Map percent to fan mode
    uint8_t fan_mode = percent_to_fan_mode(percent);

    // Update fan mode (FanMode is an enum8, not uint8)
    esp_matter_attr_val_t new_val = esp_matter_enum8(fan_mode);
    esp_err_t err = attribute::update(endpoint_id, FanControl::Id, FanControl::Attributes::FanMode::Id, &new_val);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to update fan mode: %s", esp_err_to_name(err));
        return err;
    }

    // Update speed setting based on percent
    uint8_t speed = percent_to_speed(percent, 10); // SpeedMax = 10
    new_val = esp_matter_nullable_uint8(speed);
    err = attribute::update(endpoint_id, FanControl::Id, FanControl::Attributes::SpeedSetting::Id, &new_val);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to update speed setting: %s", esp_err_to_name(err));
    }

    return err;
}

static esp_err_t handle_speed_setting_update(uint16_t endpoint_id, esp_matter_attr_val_t *val)
{
    uint8_t speed = val->val.u8;

    // Check if value is null (0xFF) - in Auto mode, SpeedSetting is null
    if (speed == 0xFF) {
        ESP_LOGI(TAG, "Speed setting set to null (Auto mode)");
        // Don't update FanMode in Auto mode - it stays as Auto
        return ESP_OK;
    }

    ESP_LOGI(TAG, "Speed setting changed to: %d", speed);

    // Convert speed to percent
    uint8_t percent = speed_to_percent(speed, 10); // SpeedMax = 10

    // Update percent setting
    esp_matter_attr_val_t new_val = esp_matter_nullable_uint8(percent);
    esp_err_t err = attribute::update(endpoint_id, FanControl::Id, FanControl::Attributes::PercentSetting::Id, &new_val);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to update percent setting: %s", esp_err_to_name(err));
        return err;
    }

    // Map percent to fan mode (FanMode is an enum8, not uint8)
    uint8_t fan_mode = percent_to_fan_mode(percent);
    new_val = esp_matter_enum8(fan_mode);
    err = attribute::update(endpoint_id, FanControl::Id, FanControl::Attributes::FanMode::Id, &new_val);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to update fan mode: %s", esp_err_to_name(err));
    }

    return err;
}

// This callback is called for every attribute update. The callback implementation shall
// handle the desired attributes and return an appropriate error code. If the attribute
// is not of your interest, please do not return an error code and strictly return ESP_OK.
static esp_err_t app_attribute_update_cb(attribute::callback_type_t type, uint16_t endpoint_id, uint32_t cluster_id,
                                         uint32_t attribute_id, esp_matter_attr_val_t *val, void *priv_data)
{
    esp_err_t err = ESP_OK;

    if (type == PRE_UPDATE) {
        /* Driver update */
        app_driver_handle_t driver_handle = (app_driver_handle_t)priv_data;
        err = app_driver_attribute_update(driver_handle, endpoint_id, cluster_id, attribute_id, val);
    } else if (type == POST_UPDATE) {
        /* Handle dead front state changes */
        if (endpoint_id == room_air_conditioner_endpoint_id &&
            cluster_id == OnOff::Id &&
            attribute_id == OnOff::Attributes::OnOff::Id) {
            // OnOff attribute changed - check for dead front state
            bool new_dead_front_state = !val->val.b; // Dead front when OnOff is False
            handle_dead_front_state_change(endpoint_id, new_dead_front_state);
        }

        /* Update display after attribute has been written to database */
        if (endpoint_id == room_air_conditioner_endpoint_id) {
            app_driver_display_update_ac_state(endpoint_id);
        }
        /* Handle fan control attribute updates with proper constraints */
        if (endpoint_id == room_air_conditioner_endpoint_id && cluster_id == FanControl::Id) {
            switch (attribute_id) {
                case FanControl::Attributes::FanMode::Id:
                    err = handle_fan_mode_update(endpoint_id, val);
                    break;
                case FanControl::Attributes::PercentSetting::Id:
                    err = handle_percent_setting_update(endpoint_id, val);
                    break;
                case FanControl::Attributes::SpeedSetting::Id:
                    err = handle_speed_setting_update(endpoint_id, val);
                    break;
                default:
                    // Other fan control attributes - no special handling needed
                    break;
            }
        }
    }

    return err;
}

extern "C" void app_main()
{
    esp_err_t err = ESP_OK;

    /* Initialize the ESP NVS layer */
    nvs_flash_init();

    /* Initialize identification LED */
    identify_led_init();

    /* Initialize driver */
    app_driver_handle_t room_air_conditioner_handle = app_driver_room_air_conditioner_init();
    app_driver_handle_t button_handle = app_driver_button_init();
    app_driver_display_init();
    app_reset_button_register(button_handle);

    /* Create a Matter node and add the mandatory Root Node device type on endpoint 0 */
    node::config_t node_config;
    node_t *node = node::create(&node_config, app_attribute_update_cb, app_identification_cb);
    ABORT_APP_ON_FAILURE(node != nullptr, ESP_LOGE(TAG, "Failed to create Matter node"));

    room_air_conditioner::config_t room_air_conditioner_config;
    room_air_conditioner_config.on_off.on_off = DEFAULT_POWER;
    // Enable auto mode (which includes heating and cooling)
    room_air_conditioner_config.thermostat.feature_flags =
        cluster::thermostat::feature::auto_mode::get_id() |
        cluster::thermostat::feature::heating::get_id() |
        cluster::thermostat::feature::cooling::get_id();

    room_air_conditioner_config.thermostat.features.heating.occupied_heating_setpoint = DEFAULT_OCCUPIED_HEATING_SETPOINT; // 20°C for heating
    room_air_conditioner_config.thermostat.features.cooling.occupied_cooling_setpoint = DEFAULT_OCCUPIED_COOLING_SETPOINT;  // 26°C for cooling
    room_air_conditioner_config.thermostat.control_sequence_of_operation = DEFAULT_CONTROL_SEQUENCE_OF_OPERATION;  // CoolingAndHeating (value 4)
    room_air_conditioner_config.thermostat.system_mode = DEFAULT_SYSTEM_MODE;  // Off (value 0)
    endpoint_t *ac_endpoint = room_air_conditioner::create(node, &room_air_conditioner_config, ENDPOINT_FLAG_NONE, room_air_conditioner_handle);
    ABORT_APP_ON_FAILURE(ac_endpoint != nullptr, ESP_LOGE(TAG, "Failed to create room air conditioner endpoint"));

    room_air_conditioner_endpoint_id = endpoint::get_id(ac_endpoint);
    ESP_LOGI(TAG, "Room Air Conditioner created with endpoint_id %d", room_air_conditioner_endpoint_id);

    // Add DeadFrontBehavior feature to On/Off cluster
    cluster_t *on_off_cluster = cluster::get(ac_endpoint, OnOff::Id);
    if (on_off_cluster) {
        esp_err_t err = cluster::on_off::feature::dead_front_behavior::add(on_off_cluster);
        if (err == ESP_OK) {
            ESP_LOGI(TAG, "DeadFrontBehavior feature added to On/Off cluster");
        } else {
            ESP_LOGE(TAG, "Failed to add DeadFrontBehavior feature: 0x%02x", err);
        }
    } else {
        ESP_LOGE(TAG, "Failed to get On/Off cluster");
    }

    // Add LocalTemperatureCalibration attribute to Thermostat cluster
    cluster_t *thermostat_cluster = cluster::get(ac_endpoint, Thermostat::Id);
    if (thermostat_cluster) {
        // Set calibration to +1.0°C (value 10 = 1.0°C in 0.1°C units)
        cluster::thermostat::attribute::create_local_temperature_calibration(thermostat_cluster, DEFAULT_LOCAL_TEMPERATURE_CALIBRATION);
        ESP_LOGI(TAG, "LocalTemperatureCalibration set to %.1f°C", DEFAULT_LOCAL_TEMPERATURE_CALIBRATION / 10.0f);
    }

    // Add fan control cluster with proper constraints
    cluster::fan_control::config_t fan_control_config;
    fan_control_config.fan_mode = 0;  // 0 = Off
    fan_control_config.fan_mode_sequence = 2;  // 2 = OffLowMedHighAuto (supports Low, Medium, High, Auto)
    fan_control_config.percent_setting = (uint8_t)0;  // Start with 0% (Off)
    fan_control_config.percent_current = 0;  // Start with 0% (Off)

    cluster_t *fan_control_cluster = cluster::fan_control::create(ac_endpoint, &fan_control_config, CLUSTER_FLAG_SERVER);
    if (fan_control_cluster) {
        ESP_LOGI(TAG, "Fan Control cluster added with proper constraints");

        // Add multi_speed feature (SPD feature flag)
        cluster::fan_control::feature::multi_speed::config_t multispeed_config;
        multispeed_config.speed_max = 10;  // Maximum speed level (0-10)
        multispeed_config.speed_setting = (uint8_t)0;  // Initial speed setting (Off)
        multispeed_config.speed_current = 0;  // Current speed (Off)

        esp_err_t err = cluster::fan_control::feature::multi_speed::add(fan_control_cluster, &multispeed_config);
        if (err == ESP_OK) {
            ESP_LOGI(TAG, "Multi-speed feature added to Fan Control cluster");
        } else {
            ESP_LOGE(TAG, "Failed to add multi-speed feature to Fan Control cluster");
        }

        // Add auto feature (AUT feature flag)
        err = cluster::fan_control::feature::fan_auto::add(fan_control_cluster);
        if (err == ESP_OK) {
            ESP_LOGI(TAG, "Auto feature added to Fan Control cluster");
        } else {
            ESP_LOGE(TAG, "Failed to add auto feature to Fan Control cluster");
        }
    } else {
        ESP_LOGE(TAG, "Failed to add Fan Control cluster");
    }

    /* Add Temperature Measurement cluster for temperature reading */
    cluster::temperature_measurement::config_t temp_meas_config;
    temp_meas_config.measured_value = DEFAULT_LOCAL_TEMPERATURE;  // 22°C in 0.01°C units
    cluster_t *temp_meas_cluster = cluster::temperature_measurement::create(ac_endpoint, &temp_meas_config, CLUSTER_FLAG_SERVER);
    if (temp_meas_cluster) {
        ESP_LOGI(TAG, "Temperature Measurement cluster added with initial value %d°C", DEFAULT_LOCAL_TEMPERATURE / 100.0f);
    } else {
        ESP_LOGE(TAG, "Failed to add Temperature Measurement cluster");
    }

    /* Add Relative Humidity Measurement cluster for humidity reading */
    cluster::relative_humidity_measurement::config_t hum_meas_config;
    hum_meas_config.measured_value = DEFAULT_RELATIVE_HUMIDITY;  // 50% in 0.01% units
    cluster_t *hum_meas_cluster = cluster::relative_humidity_measurement::create(ac_endpoint, &hum_meas_config, CLUSTER_FLAG_SERVER);
    if (hum_meas_cluster) {
        ESP_LOGI(TAG, "Relative Humidity Measurement cluster added with initial value %d%%", DEFAULT_RELATIVE_HUMIDITY / 100.0f);
    } else {
        ESP_LOGE(TAG, "Failed to add Relative Humidity Measurement cluster");
    }

    /* Initialize SCD40 sensor */
    scd40_handle = scd40_init();
    if (scd40_handle != NULL) {
        /* Start SCD40 periodic measurement */
        esp_err_t scd40_ret = scd40_start_periodic_measurement(scd40_handle);
        if (scd40_ret == ESP_OK) {
            ESP_LOGI(TAG, "SCD40 sensor initialized and measurement started");
        } else {
            ESP_LOGW(TAG, "Failed to start SCD40 periodic measurement, continuing with simulated sensor data");
            // Continue without aborting - we can still test the Matter endpoints
        }
    } else {
        ESP_LOGW(TAG, "Failed to initialize SCD40 sensor, continuing with simulated sensor data");
        // Continue without aborting - we can still test the Matter endpoints
    }

    /* Create sensor reading task */
    xTaskCreate(sensor_reading_task, "sensor_task", 4096, NULL, 5, NULL);
    ESP_LOGI(TAG, "Sensor reading task created");

    /* Show initial AC status on display */
    app_driver_display_update_ac_state(room_air_conditioner_endpoint_id);


#if CHIP_DEVICE_CONFIG_ENABLE_THREAD
    /* Set OpenThread platform config */
    esp_openthread_platform_config_t config = {
        .radio_config = ESP_OPENTHREAD_DEFAULT_RADIO_CONFIG(),
        .host_config = ESP_OPENTHREAD_DEFAULT_HOST_CONFIG(),
        .port_config = ESP_OPENTHREAD_DEFAULT_PORT_CONFIG(),
    };
    set_openthread_platform_config(&config);
#endif

    /* Matter start */
    err = esp_matter::start(app_event_cb);
    ABORT_APP_ON_FAILURE(err == ESP_OK, ESP_LOGE(TAG, "Failed to start Matter, err:%d", err));

    /* Starting driver with default values */
    app_driver_room_air_conditioner_set_defaults(room_air_conditioner_endpoint_id);

    /* Update display with initial AC state */
    app_driver_display_update_ac_state(room_air_conditioner_endpoint_id);

#if CONFIG_ENABLE_CHIP_SHELL
    esp_matter::console::diagnostics_register_commands();
    esp_matter::console::wifi_register_commands();
    esp_matter::console::factoryreset_register_commands();
    esp_matter::console::init();
#endif
}
