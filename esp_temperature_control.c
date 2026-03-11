#include "esp_temperature_control.h"

static const char *TAG = "esp_temperature_control";

static float current_temperature = ESP_TEMPERATURE_CONTROL_DEFAULT_CURRENT_C;
static SemaphoreHandle_t s_temp_lock = NULL;
static float min_temperature = ESP_TEMPERATURE_CONTROL_DEFAULT_MIN_C;
static float max_temperature = ESP_TEMPERATURE_CONTROL_DEFAULT_MAX_C;
static esp_temperature_control_min_reached_cb_t s_min_reached_callback = NULL;
static void *s_min_reached_user_ctx = NULL;
static esp_temperature_control_max_reached_cb_t s_max_reached_callback = NULL;
static void *s_max_reached_user_ctx = NULL;
static esp_temperature_control_normal_cb_t s_normal_callback = NULL;
static void *s_normal_user_ctx = NULL;

static void ensure_temp_lock(void)
{
    if (s_temp_lock == NULL) {
        s_temp_lock = xSemaphoreCreateMutex();
    }
}

esp_err_t esp_temperature_control_init(
    float min_temperature_c,
    float max_temperature_c,
    esp_temperature_control_min_reached_cb_t min_callback,
    void *min_user_ctx,
    esp_temperature_control_max_reached_cb_t max_callback,
    void *max_user_ctx,
    esp_temperature_control_normal_cb_t normal_callback,
    void *normal_user_ctx)
{
    if (!isfinite(min_temperature_c) ||
        !isfinite(max_temperature_c) ||
        min_temperature_c >= max_temperature_c) {
        return ESP_ERR_INVALID_ARG;
    }

    ensure_temp_lock();
    if (s_temp_lock == NULL) {
        return ESP_ERR_NO_MEM;
    }

    xSemaphoreTake(s_temp_lock, portMAX_DELAY);
    min_temperature = min_temperature_c;
    max_temperature = max_temperature_c;
    s_min_reached_callback = min_callback;
    s_min_reached_user_ctx = min_user_ctx;
    s_max_reached_callback = max_callback;
    s_max_reached_user_ctx = max_user_ctx;
    s_normal_callback = normal_callback;
    s_normal_user_ctx = normal_user_ctx;
    current_temperature = ESP_TEMPERATURE_CONTROL_DEFAULT_CURRENT_C;
    xSemaphoreGive(s_temp_lock);

    return ESP_OK;
}

void esp_temperature_control_update_current_temperature(float temperature_c)
{
    esp_temperature_control_min_reached_cb_t min_callback_to_call = NULL;
    void *min_callback_user_ctx = NULL;
    float min_callback_current_temperature = 0.0f;
    float min_callback_min_temperature = 0.0f;
    esp_temperature_control_max_reached_cb_t max_callback_to_call = NULL;
    void *max_callback_user_ctx = NULL;
    float max_callback_current_temperature = 0.0f;
    float max_callback_max_temperature = 0.0f;
    esp_temperature_control_normal_cb_t normal_callback_to_call = NULL;
    void *normal_callback_user_ctx = NULL;
    float normal_callback_current_temperature = 0.0f;
    //float normal_callback_min_temperature = 0.0f;
    //float normal_callback_max_temperature = 0.0f;

    if (!isfinite(temperature_c)) {
        ESP_LOGW(TAG, "Ignoring invalid temperature value");
        return;
    }

    ensure_temp_lock();
    if (s_temp_lock != NULL) {
        xSemaphoreTake(s_temp_lock, portMAX_DELAY);
    }

    const float previous_temperature = current_temperature;
    current_temperature = temperature_c;

    if (s_min_reached_callback != NULL &&
        current_temperature <= min_temperature) {
        min_callback_to_call = s_min_reached_callback;
        min_callback_user_ctx = s_min_reached_user_ctx;
        min_callback_current_temperature = current_temperature;
        min_callback_min_temperature = min_temperature;
    }

    if (s_max_reached_callback != NULL &&
        current_temperature >= max_temperature) {
        max_callback_to_call = s_max_reached_callback;
        max_callback_user_ctx = s_max_reached_user_ctx;
        max_callback_current_temperature = current_temperature;
        max_callback_max_temperature = max_temperature;
    }

    if( s_normal_callback != NULL &&
        current_temperature > min_temperature &&
        current_temperature < max_temperature) {
        normal_callback_to_call = s_normal_callback;
        normal_callback_user_ctx = s_normal_user_ctx;
        normal_callback_current_temperature = current_temperature;
    }

    /*
    const bool previous_is_normal =
        (previous_temperature > min_temperature) && (previous_temperature < max_temperature);
    const bool current_is_normal =
        (current_temperature > min_temperature) && (current_temperature < max_temperature);
    
    if (s_normal_callback != NULL &&
        !previous_is_normal &&
        current_is_normal) {
        normal_callback_to_call = s_normal_callback;
        normal_callback_user_ctx = s_normal_user_ctx;
        normal_callback_current_temperature = current_temperature;
        //normal_callback_min_temperature = min_temperature;
        //normal_callback_max_temperature = max_temperature;
    }
*/

    if (s_temp_lock != NULL) {
        xSemaphoreGive(s_temp_lock);
    }

    if (min_callback_to_call != NULL) {
        min_callback_to_call(min_callback_current_temperature,
                             min_callback_min_temperature,
                             min_callback_user_ctx);
    }

    if (max_callback_to_call != NULL) {
        max_callback_to_call(max_callback_current_temperature,
                             max_callback_max_temperature,
                             max_callback_user_ctx);
    }

    if (normal_callback_to_call != NULL) {
        normal_callback_to_call(normal_callback_current_temperature,
                                //normal_callback_min_temperature,
                                //normal_callback_max_temperature,
                                normal_callback_user_ctx);
    }
}

float esp_temperature_control_get_current_temperature(void)
{
    float temperature = 0.0f;

    ensure_temp_lock();
    if (s_temp_lock != NULL) {
        xSemaphoreTake(s_temp_lock, portMAX_DELAY);
    }

    temperature = current_temperature;

    if (s_temp_lock != NULL) {
        xSemaphoreGive(s_temp_lock);
    }

    return temperature;
}

esp_err_t esp_temperature_control_set_min_temperature(float min_temperature_c)
{
    if (!isfinite(min_temperature_c)) {
        return ESP_ERR_INVALID_ARG;
    }

    ensure_temp_lock();
    if (s_temp_lock != NULL) {
        xSemaphoreTake(s_temp_lock, portMAX_DELAY);
    }

    if (min_temperature_c >= max_temperature) {
        if (s_temp_lock != NULL) {
            xSemaphoreGive(s_temp_lock);
        }
        return ESP_ERR_INVALID_ARG;
    }

    min_temperature = min_temperature_c;

    if (s_temp_lock != NULL) {
        xSemaphoreGive(s_temp_lock);
    }

    return ESP_OK;
}

esp_err_t esp_temperature_control_set_max_temperature(float max_temperature_c)
{
    if (!isfinite(max_temperature_c)) {
        return ESP_ERR_INVALID_ARG;
    }

    ensure_temp_lock();
    if (s_temp_lock != NULL) {
        xSemaphoreTake(s_temp_lock, portMAX_DELAY);
    }

    if (max_temperature_c <= min_temperature) {
        if (s_temp_lock != NULL) {
            xSemaphoreGive(s_temp_lock);
        }
        return ESP_ERR_INVALID_ARG;
    }

    max_temperature = max_temperature_c;

    if (s_temp_lock != NULL) {
        xSemaphoreGive(s_temp_lock);
    }

    return ESP_OK;
}

esp_err_t esp_temperature_control_register_min_temperature_callback(
    esp_temperature_control_min_reached_cb_t callback,
    void *user_ctx)
{
    ensure_temp_lock();
    if (s_temp_lock != NULL) {
        xSemaphoreTake(s_temp_lock, portMAX_DELAY);
    }

    s_min_reached_callback = callback;
    s_min_reached_user_ctx = user_ctx;

    if (s_temp_lock != NULL) {
        xSemaphoreGive(s_temp_lock);
    }

    return ESP_OK;
}

esp_err_t esp_temperature_control_register_max_temperature_callback(
    esp_temperature_control_max_reached_cb_t callback,
    void *user_ctx)
{
    ensure_temp_lock();
    if (s_temp_lock != NULL) {
        xSemaphoreTake(s_temp_lock, portMAX_DELAY);
    }

    s_max_reached_callback = callback;
    s_max_reached_user_ctx = user_ctx;

    if (s_temp_lock != NULL) {
        xSemaphoreGive(s_temp_lock);
    }

    return ESP_OK;
}

esp_err_t esp_temperature_control_register_normal_temperature_callback(
    esp_temperature_control_normal_cb_t callback,
    void *user_ctx)
{
    ensure_temp_lock();
    if (s_temp_lock != NULL) {
        xSemaphoreTake(s_temp_lock, portMAX_DELAY);
    }

    s_normal_callback = callback;
    s_normal_user_ctx = user_ctx;

    if (s_temp_lock != NULL) {
        xSemaphoreGive(s_temp_lock);
    }

    return ESP_OK;
}

static void esp_timesync_scheduler_task(void *arg)
{
    (void)arg;

    while (true) {
        //ESP_LOGI(TAG, "Temperatura: %.1fC", esp_temperature_control_get_current_temperature());
        vTaskDelay(pdMS_TO_TICKS(1500));
 
    }

    ESP_LOGI(TAG, "Time sync scheduler task exiting");
}