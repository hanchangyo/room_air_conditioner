/*
   This example code is in the Public Domain (or CC0 licensed, at your option.)

   Unless required by applicable law or agreed to in writing, this
   software is distributed on an "AS IS" BASIS, WITHOUT WARRANTIES OR
   CONDITIONS OF ANY KIND, either express or implied.
*/

#include <stdlib.h>
#include <string.h>

#include <esp_log.h>
#include <esp_matter.h>

#include <app_priv.h>
#include <app_display.h>
#include <app_scd40.h>
#include <device.h>

using namespace chip::app::Clusters;
using namespace esp_matter;

static const char *TAG = "app_driver";
extern uint16_t room_air_conditioner_endpoint_id;
extern bool is_dead_front_state;
extern bool setting_best_effort_values;

// Global display handle
static app_display_handle_t s_ac_display_handle = NULL;

/* Do any conversions/remapping for the actual value here */
static esp_err_t app_driver_room_air_conditioner_set_power(led_driver_handle_t handle, esp_matter_attr_val_t *val)
{
    return led_driver_set_power(handle, val->val.b);
}

/* Button callback for On/Off toggle */
static void app_driver_button_onoff_toggle_cb(void *arg, void *data)
{
    ESP_LOGI(TAG, "On/Off toggle button pressed (GPIO %d)", BUTTON_GPIO_ON_OFF);
    uint16_t endpoint_id = room_air_conditioner_endpoint_id;
    uint32_t cluster_id = OnOff::Id;
    uint32_t attribute_id = OnOff::Attributes::OnOff::Id;

    attribute_t *attribute = attribute::get(endpoint_id, cluster_id, attribute_id);
    if (attribute == NULL) {
        ESP_LOGE(TAG, "Failed to get OnOff attribute");
        return;
    }

    esp_matter_attr_val_t val = esp_matter_invalid(NULL);
    attribute::get_val(attribute, &val);
    val.val.b = !val.val.b;
    attribute::update(endpoint_id, cluster_id, attribute_id, &val);

    ESP_LOGI(TAG, "AC power toggled to: %s", val.val.b ? "ON" : "OFF");

    // Update display to reflect the new state
    app_driver_display_update_ac_state(endpoint_id);
}

/* Button callback for Cooling mode */
static void app_driver_button_cool_mode_cb(void *arg, void *data)
{
    ESP_LOGI(TAG, "Cool mode button pressed (GPIO %d)", BUTTON_GPIO_COOL_MODE);
    uint16_t endpoint_id = room_air_conditioner_endpoint_id;
    uint32_t cluster_id = Thermostat::Id;
    uint32_t attribute_id = Thermostat::Attributes::SystemMode::Id;

    attribute_t *attribute = attribute::get(endpoint_id, cluster_id, attribute_id);
    if (attribute == NULL) {
        ESP_LOGE(TAG, "Failed to get SystemMode attribute");
        return;
    }

    esp_matter_attr_val_t val = esp_matter_enum8(THERMOSTAT_SYSTEM_MODE_COOL);
    attribute::update(endpoint_id, cluster_id, attribute_id, &val);

    ESP_LOGI(TAG, "System mode set to COOL");

    // Update display to reflect the new system mode
    app_driver_display_update_ac_state(endpoint_id);
}

/* Button callback for Heating mode */
static void app_driver_button_heat_mode_cb(void *arg, void *data)
{
    ESP_LOGI(TAG, "Heat mode button pressed (GPIO %d)", BUTTON_GPIO_HEAT_MODE);
    uint16_t endpoint_id = room_air_conditioner_endpoint_id;
    uint32_t cluster_id = Thermostat::Id;
    uint32_t attribute_id = Thermostat::Attributes::SystemMode::Id;

    attribute_t *attribute = attribute::get(endpoint_id, cluster_id, attribute_id);
    if (attribute == NULL) {
        ESP_LOGE(TAG, "Failed to get SystemMode attribute");
        return;
    }

    esp_matter_attr_val_t val = esp_matter_enum8(THERMOSTAT_SYSTEM_MODE_HEAT);
    attribute::update(endpoint_id, cluster_id, attribute_id, &val);

    ESP_LOGI(TAG, "System mode set to HEAT");

    // Update display to reflect the new system mode
    app_driver_display_update_ac_state(endpoint_id);
}

/* Button callback for Auto mode */
static void app_driver_button_auto_mode_cb(void *arg, void *data)
{
    ESP_LOGI(TAG, "Auto mode button pressed (GPIO %d)", BUTTON_GPIO_AUTO_MODE);
    uint16_t endpoint_id = room_air_conditioner_endpoint_id;
    uint32_t cluster_id = Thermostat::Id;
    uint32_t attribute_id = Thermostat::Attributes::SystemMode::Id;

    attribute_t *attribute = attribute::get(endpoint_id, cluster_id, attribute_id);
    if (attribute == NULL) {
        ESP_LOGE(TAG, "Failed to get SystemMode attribute");
        return;
    }

    esp_matter_attr_val_t val = esp_matter_enum8(THERMOSTAT_SYSTEM_MODE_AUTO);
    attribute::update(endpoint_id, cluster_id, attribute_id, &val);

    ESP_LOGI(TAG, "System mode set to AUTO");

    // Update display to reflect the new system mode
    app_driver_display_update_ac_state(endpoint_id);
}


esp_err_t app_driver_attribute_update(app_driver_handle_t driver_handle, uint16_t endpoint_id, uint32_t cluster_id,
                                      uint32_t attribute_id, esp_matter_attr_val_t *val)
{
    esp_err_t err = ESP_OK;
    if (endpoint_id == room_air_conditioner_endpoint_id) {
        // Check for dead front state - other clusters should return INVALID_IN_STATE
        // But allow updates when we're setting best effort values
        if (is_dead_front_state && !setting_best_effort_values && cluster_id != OnOff::Id) {
            ESP_LOGW(TAG, "Device in dead front state, rejecting attribute update for cluster 0x%04x", cluster_id);
            return ESP_ERR_INVALID_STATE; // This will be converted to INVALID_IN_STATE by Matter
        }

        led_driver_handle_t handle = (led_driver_handle_t)driver_handle;
        if (cluster_id == OnOff::Id) {
            if (attribute_id == OnOff::Attributes::OnOff::Id) {
                err = app_driver_room_air_conditioner_set_power(handle, val);
            }
        }
    }
    return err;
}

esp_err_t app_driver_room_air_conditioner_set_defaults(uint16_t endpoint_id)
{
    esp_err_t err = ESP_OK;
    void *priv_data = endpoint::get_priv_data(endpoint_id);
    led_driver_handle_t handle = (led_driver_handle_t)priv_data;
    esp_matter_attr_val_t val = esp_matter_invalid(NULL);

    /* Setting power */
    attribute_t *attribute = attribute::get(endpoint_id, OnOff::Id, OnOff::Attributes::OnOff::Id);
    attribute::get_val(attribute, &val);
    err |= app_driver_room_air_conditioner_set_power(handle, &val);

    return err;
}

app_driver_handle_t app_driver_room_air_conditioner_init()
{
    /* Initialize led */
    led_driver_config_t config = led_driver_get_config();
    led_driver_handle_t handle = led_driver_init(&config);
    return (app_driver_handle_t)handle;
}

app_driver_handle_t app_driver_button_init()
{
    button_handle_t handle_onoff = NULL;
    button_handle_t handle_cool = NULL;
    button_handle_t handle_heat = NULL;
    button_handle_t handle_auto = NULL;

    const button_config_t btn_cfg = {0};

    // Initialize On/Off toggle button
    button_gpio_config_t btn_gpio_cfg_onoff = button_driver_get_config();
    btn_gpio_cfg_onoff.gpio_num = BUTTON_GPIO_ON_OFF;

    if (iot_button_new_gpio_device(&btn_cfg, &btn_gpio_cfg_onoff, &handle_onoff) != ESP_OK) {
        ESP_LOGE(TAG, "Failed to create On/Off button device (GPIO %d)", BUTTON_GPIO_ON_OFF);
    } else {
        iot_button_register_cb(handle_onoff, BUTTON_PRESS_DOWN, NULL, app_driver_button_onoff_toggle_cb, NULL);
        ESP_LOGI(TAG, "On/Off toggle button initialized on GPIO %d", BUTTON_GPIO_ON_OFF);
    }

    // Initialize Cool mode button
    button_gpio_config_t btn_gpio_cfg_cool = button_driver_get_config();
    btn_gpio_cfg_cool.gpio_num = BUTTON_GPIO_COOL_MODE;

    if (iot_button_new_gpio_device(&btn_cfg, &btn_gpio_cfg_cool, &handle_cool) != ESP_OK) {
        ESP_LOGE(TAG, "Failed to create Cool mode button device (GPIO %d)", BUTTON_GPIO_COOL_MODE);
    } else {
        iot_button_register_cb(handle_cool, BUTTON_PRESS_DOWN, NULL, app_driver_button_cool_mode_cb, NULL);
        ESP_LOGI(TAG, "Cool mode button initialized on GPIO %d", BUTTON_GPIO_COOL_MODE);
    }

    // Initialize Heat mode button
    button_gpio_config_t btn_gpio_cfg_heat = button_driver_get_config();
    btn_gpio_cfg_heat.gpio_num = BUTTON_GPIO_HEAT_MODE;

    if (iot_button_new_gpio_device(&btn_cfg, &btn_gpio_cfg_heat, &handle_heat) != ESP_OK) {
        ESP_LOGE(TAG, "Failed to create Heat mode button device (GPIO %d)", BUTTON_GPIO_HEAT_MODE);
    } else {
        iot_button_register_cb(handle_heat, BUTTON_PRESS_DOWN, NULL, app_driver_button_heat_mode_cb, NULL);
        ESP_LOGI(TAG, "Heat mode button initialized on GPIO %d", BUTTON_GPIO_HEAT_MODE);
    }

    // Initialize Auto mode button
    button_gpio_config_t btn_gpio_cfg_auto = button_driver_get_config();
    btn_gpio_cfg_auto.gpio_num = BUTTON_GPIO_AUTO_MODE;

    if (iot_button_new_gpio_device(&btn_cfg, &btn_gpio_cfg_auto, &handle_auto) != ESP_OK) {
        ESP_LOGE(TAG, "Failed to create Auto mode button device (GPIO %d)", BUTTON_GPIO_AUTO_MODE);
    } else {
        iot_button_register_cb(handle_auto, BUTTON_PRESS_DOWN, NULL, app_driver_button_auto_mode_cb, NULL);
        ESP_LOGI(TAG, "Auto mode button initialized on GPIO %d", BUTTON_GPIO_AUTO_MODE);
    }

    // Return the first button handle (for compatibility with reset button registration)
    // The reset button registration will use the On/Off button
    return (app_driver_handle_t)handle_onoff;
}

app_driver_handle_t app_driver_display_init()
{
    /* Initialize dual display system */
    esp_err_t ret = app_display_init_dual();
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "Display initialization failed, continuing without display");
        return NULL;
    }

    // Get AC display handle
    s_ac_display_handle = app_display_get_handle(DISPLAY_TYPE_AC);
    if (s_ac_display_handle == NULL) {
        ESP_LOGW(TAG, "AC display not available");
    }

    return s_ac_display_handle;
}

esp_err_t app_driver_display_update_ac_state(uint16_t endpoint_id)
{
    if (s_ac_display_handle == NULL) {
        // Display not initialized, just return OK to avoid errors
        return ESP_OK;
    }

    // Read AC state from Matter attributes
    ac_display_state_t ac_state = {0};

    // Set default values
    ac_state.local_temperature = DEFAULT_LOCAL_TEMPERATURE;  // 22°C default
    ac_state.cooling_setpoint = DEFAULT_OCCUPIED_COOLING_SETPOINT;   // 26°C default
    ac_state.heating_setpoint = DEFAULT_OCCUPIED_HEATING_SETPOINT;   // 20°C default

    // Get OnOff attribute (power state)
    attribute_t *on_off_attr = attribute::get(endpoint_id, OnOff::Id, OnOff::Attributes::OnOff::Id);
    if (on_off_attr) {
        esp_matter_attr_val_t val = esp_matter_invalid(NULL);
        if (attribute::get_val(on_off_attr, &val) == ESP_OK) {
            ac_state.power_on = val.val.b;
        }
    }

    // Get Temperature Measurement attribute
    attribute_t *temp_meas_attr = attribute::get(endpoint_id, TemperatureMeasurement::Id, TemperatureMeasurement::Attributes::MeasuredValue::Id);
    if (temp_meas_attr) {
        esp_matter_attr_val_t val = esp_matter_invalid(NULL);
        if (attribute::get_val(temp_meas_attr, &val) == ESP_OK) {
            ac_state.local_temperature = val.val.i16;
        }
    }

    // Get Thermostat attributes
    attribute_t *cooling_setpoint_attr = attribute::get(endpoint_id, Thermostat::Id, Thermostat::Attributes::OccupiedCoolingSetpoint::Id);
    if (cooling_setpoint_attr) {
        esp_matter_attr_val_t val = esp_matter_invalid(NULL);
        if (attribute::get_val(cooling_setpoint_attr, &val) == ESP_OK) {
            ac_state.cooling_setpoint = val.val.i16;
        }
    }

    attribute_t *heating_setpoint_attr = attribute::get(endpoint_id, Thermostat::Id, Thermostat::Attributes::OccupiedHeatingSetpoint::Id);
    if (heating_setpoint_attr) {
        esp_matter_attr_val_t val = esp_matter_invalid(NULL);
        if (attribute::get_val(heating_setpoint_attr, &val) == ESP_OK) {
            ac_state.heating_setpoint = val.val.i16;
        }
    }

    attribute_t *system_mode_attr = attribute::get(endpoint_id, Thermostat::Id, Thermostat::Attributes::SystemMode::Id);
    if (system_mode_attr) {
        esp_matter_attr_val_t val = esp_matter_invalid(NULL);
        if (attribute::get_val(system_mode_attr, &val) == ESP_OK) {
            ac_state.system_mode = val.val.u8;
        }
    }

    // Get Fan Control attributes
    attribute_t *fan_mode_attr = attribute::get(endpoint_id, FanControl::Id, FanControl::Attributes::FanMode::Id);
    if (fan_mode_attr) {
        esp_matter_attr_val_t val = esp_matter_invalid(NULL);
        if (attribute::get_val(fan_mode_attr, &val) == ESP_OK) {
            ac_state.fan_mode = val.val.u8;
        }
    }

    // Prefer PercentSetting (0x0002) if available; otherwise fall back to PercentCurrent (0x0003)
    do {
        attribute_t *percent_setting_attr = attribute::get(endpoint_id, FanControl::Id, FanControl::Attributes::PercentSetting::Id);
        if (percent_setting_attr) {
            esp_matter_attr_val_t val = esp_matter_invalid(NULL);
            if (attribute::get_val(percent_setting_attr, &val) == ESP_OK) {
                // Treat 0xFF as null for uint8 nullable
                if (val.val.u8 != 0xFF) {
                    ac_state.fan_percent = val.val.u8;
                    break;
                }
            }
        }
        attribute_t *percent_current_attr = attribute::get(endpoint_id, FanControl::Id, FanControl::Attributes::PercentCurrent::Id);
        if (percent_current_attr) {
            esp_matter_attr_val_t val = esp_matter_invalid(NULL);
            if (attribute::get_val(percent_current_attr, &val) == ESP_OK) {
                ac_state.fan_percent = val.val.u8;
            }
        }
    } while (0);

    // Update display with AC state
    return app_display_update_ac_state(s_ac_display_handle, &ac_state);
}

esp_err_t app_driver_display_update_ac_state_with_temp(uint16_t endpoint_id, int16_t local_temperature)
{
    if (s_ac_display_handle == NULL) {
        // Display not initialized, just return OK to avoid errors
        return ESP_OK;
    }

    // Read AC state from Matter attributes
    ac_display_state_t ac_state = {0};

    // Use provided temperature
    ac_state.local_temperature = local_temperature;

    // Set default values for other fields
    ac_state.cooling_setpoint = DEFAULT_OCCUPIED_COOLING_SETPOINT;   // 26°C default
    ac_state.heating_setpoint = DEFAULT_OCCUPIED_HEATING_SETPOINT;   // 20°C default

    // Get OnOff attribute (power state)
    attribute_t *on_off_attr = attribute::get(endpoint_id, OnOff::Id, OnOff::Attributes::OnOff::Id);
    if (on_off_attr) {
        esp_matter_attr_val_t val = esp_matter_invalid(NULL);
        if (attribute::get_val(on_off_attr, &val) == ESP_OK) {
            ac_state.power_on = val.val.b;
        }
    }

    // Get Thermostat attributes
    attribute_t *cooling_setpoint_attr = attribute::get(endpoint_id, Thermostat::Id, Thermostat::Attributes::OccupiedCoolingSetpoint::Id);
    if (cooling_setpoint_attr) {
        esp_matter_attr_val_t val = esp_matter_invalid(NULL);
        if (attribute::get_val(cooling_setpoint_attr, &val) == ESP_OK) {
            ac_state.cooling_setpoint = val.val.i16;
        }
    }

    attribute_t *heating_setpoint_attr = attribute::get(endpoint_id, Thermostat::Id, Thermostat::Attributes::OccupiedHeatingSetpoint::Id);
    if (heating_setpoint_attr) {
        esp_matter_attr_val_t val = esp_matter_invalid(NULL);
        if (attribute::get_val(heating_setpoint_attr, &val) == ESP_OK) {
            ac_state.heating_setpoint = val.val.i16;
        }
    }

    attribute_t *system_mode_attr = attribute::get(endpoint_id, Thermostat::Id, Thermostat::Attributes::SystemMode::Id);
    if (system_mode_attr) {
        esp_matter_attr_val_t val = esp_matter_invalid(NULL);
        if (attribute::get_val(system_mode_attr, &val) == ESP_OK) {
            ac_state.system_mode = val.val.u8;
        }
    }

    // Get Fan Control attributes
    attribute_t *fan_mode_attr = attribute::get(endpoint_id, FanControl::Id, FanControl::Attributes::FanMode::Id);
    if (fan_mode_attr) {
        esp_matter_attr_val_t val = esp_matter_invalid(NULL);
        if (attribute::get_val(fan_mode_attr, &val) == ESP_OK) {
            ac_state.fan_mode = val.val.u8;
        }
    }

    // Prefer PercentSetting (0x0002) if available; otherwise fall back to PercentCurrent (0x0003)
    do {
        attribute_t *percent_setting_attr = attribute::get(endpoint_id, FanControl::Id, FanControl::Attributes::PercentSetting::Id);
        if (percent_setting_attr) {
            esp_matter_attr_val_t val = esp_matter_invalid(NULL);
            if (attribute::get_val(percent_setting_attr, &val) == ESP_OK) {
                if (val.val.u8 != 0xFF) {
                    ac_state.fan_percent = val.val.u8;
                    break;
                }
            }
        }
        attribute_t *percent_current_attr = attribute::get(endpoint_id, FanControl::Id, FanControl::Attributes::PercentCurrent::Id);
        if (percent_current_attr) {
            esp_matter_attr_val_t val = esp_matter_invalid(NULL);
            if (attribute::get_val(percent_current_attr, &val) == ESP_OK) {
                ac_state.fan_percent = val.val.u8;
            }
        }
    } while (0);

    // Update display with AC state
    return app_display_update_ac_state(s_ac_display_handle, &ac_state);
}

esp_err_t app_driver_display_update_sensors(const scd40_measurement_t *measurement)
{
    if (measurement == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    // Update sensor display with SCD40 data
    return app_display_update_sensors(measurement);
}
