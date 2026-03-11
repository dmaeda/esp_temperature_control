#pragma once

#ifndef ESP_TEMPERATURE_CONTROL_H
#define ESP_TEMPERATURE_CONTROL_H

#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "sdkconfig.h"
#include <math.h>

#include "esp_log.h"

#define ESP_TEMPERATURE_CONTROL_DEFAULT_CURRENT_C (0.0f)
#define ESP_TEMPERATURE_CONTROL_DEFAULT_MIN_C     (25.0f)
#define ESP_TEMPERATURE_CONTROL_DEFAULT_MAX_C     (26.5f)

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*esp_temperature_control_min_reached_cb_t)(float current_temperature,
														 float min_temperature,
														 void *user_ctx);

typedef void (*esp_temperature_control_max_reached_cb_t)(float current_temperature,
														 float max_temperature,
														 void *user_ctx);

typedef void (*esp_temperature_control_normal_cb_t)(float current_temperature,
													//float min_temperature,
													//float max_temperature,
													void *user_ctx);

esp_err_t esp_temperature_control_init(
	float min_temperature_c,
	float max_temperature_c,
	esp_temperature_control_min_reached_cb_t min_callback,
	void *min_user_ctx,
	esp_temperature_control_max_reached_cb_t max_callback,
	void *max_user_ctx,
	esp_temperature_control_normal_cb_t normal_callback,
	void *normal_user_ctx);

void esp_temperature_control_update_current_temperature(float temperature_c);
float esp_temperature_control_get_current_temperature(void);
float esp_temperature_control_get_min_temperature(void);
float esp_temperature_control_get_max_temperature(void);
esp_err_t esp_temperature_control_set_thresholds(float min_temperature_c,
									 float max_temperature_c);
esp_err_t esp_temperature_control_set_min_temperature(float min_temperature_c);
esp_err_t esp_temperature_control_set_max_temperature(float max_temperature_c);
esp_err_t esp_temperature_control_register_min_temperature_callback(
	esp_temperature_control_min_reached_cb_t callback,
	void *user_ctx);
esp_err_t esp_temperature_control_register_max_temperature_callback(
	esp_temperature_control_max_reached_cb_t callback,
	void *user_ctx);
esp_err_t esp_temperature_control_register_normal_temperature_callback(
	esp_temperature_control_normal_cb_t callback,
	void *user_ctx);


#endif // ESP_TEMPERATURE_CONTROL_H
#ifdef __cplusplus
}
#endif