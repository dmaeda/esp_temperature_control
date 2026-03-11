#include "esp_temperature_control.h"
#include "nvs.h"

static const char *TAG = "esp_temperature_control";

#define ESP_TEMPERATURE_CONTROL_NVS_NAMESPACE "storage"
#define ESP_TEMPERATURE_CONTROL_NVS_KEY_MIN   "temp_min"
#define ESP_TEMPERATURE_CONTROL_NVS_KEY_MAX   "temp_max"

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

static esp_err_t load_thresholds_from_nvs(float *saved_min_temperature,
                                          float *saved_max_temperature)
{
    if (saved_min_temperature == NULL || saved_max_temperature == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    nvs_handle_t nvs = 0;
    esp_err_t err = nvs_open(ESP_TEMPERATURE_CONTROL_NVS_NAMESPACE, NVS_READONLY, &nvs);
    if (err != ESP_OK) {
        return err;
    }

    size_t saved_min_size = sizeof(*saved_min_temperature);
    size_t saved_max_size = sizeof(*saved_max_temperature);
    esp_err_t min_err = nvs_get_blob(nvs,
                                     ESP_TEMPERATURE_CONTROL_NVS_KEY_MIN,
                                     saved_min_temperature,
                                     &saved_min_size);
    esp_err_t max_err = nvs_get_blob(nvs,
                                     ESP_TEMPERATURE_CONTROL_NVS_KEY_MAX,
                                     saved_max_temperature,
                                     &saved_max_size);
    nvs_close(nvs);

    if (min_err != ESP_OK) {
        return min_err;
    }

    if (max_err != ESP_OK) {
        return max_err;
    }

    if (saved_min_size != sizeof(*saved_min_temperature) ||
        saved_max_size != sizeof(*saved_max_temperature) ||
        !isfinite(*saved_min_temperature) ||
        !isfinite(*saved_max_temperature) ||
        *saved_min_temperature >= *saved_max_temperature) {
        return ESP_ERR_INVALID_STATE;
    }

    return ESP_OK;
}

static esp_err_t save_thresholds_to_nvs(float min_temperature_c, float max_temperature_c)
{
    nvs_handle_t nvs = 0;
    esp_err_t err = nvs_open(ESP_TEMPERATURE_CONTROL_NVS_NAMESPACE, NVS_READWRITE, &nvs);
    if (err != ESP_OK) {
        return err;
    }

    err = nvs_set_blob(nvs,
                       ESP_TEMPERATURE_CONTROL_NVS_KEY_MIN,
                       &min_temperature_c,
                       sizeof(min_temperature_c));
    if (err == ESP_OK) {
        err = nvs_set_blob(nvs,
                           ESP_TEMPERATURE_CONTROL_NVS_KEY_MAX,
                           &max_temperature_c,
                           sizeof(max_temperature_c));
    }
    if (err == ESP_OK) {
        err = nvs_commit(nvs);
    }

    nvs_close(nvs);
    return err;
}

static esp_err_t apply_thresholds(float min_temperature_c,
                                  float max_temperature_c,
                                  bool persist_to_nvs)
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

    if (xSemaphoreTake(s_temp_lock, portMAX_DELAY) != pdTRUE) {
        return ESP_FAIL;
    }

    const float previous_min_temperature = min_temperature;
    const float previous_max_temperature = max_temperature;
    min_temperature = min_temperature_c;
    max_temperature = max_temperature_c;
    xSemaphoreGive(s_temp_lock);

    if (!persist_to_nvs) {
        return ESP_OK;
    }

    esp_err_t err = save_thresholds_to_nvs(min_temperature_c, max_temperature_c);
    if (err == ESP_OK) {
        return ESP_OK;
    }

    if (xSemaphoreTake(s_temp_lock, portMAX_DELAY) == pdTRUE) {
        min_temperature = previous_min_temperature;
        max_temperature = previous_max_temperature;
        xSemaphoreGive(s_temp_lock);
    }

    ESP_LOGW(TAG, "Failed to persist temperature thresholds: %s", esp_err_to_name(err));
    return err;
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

    float stored_min_temperature = 0.0f;
    float stored_max_temperature = 0.0f;
    esp_err_t load_err = load_thresholds_from_nvs(&stored_min_temperature, &stored_max_temperature);
    if (load_err == ESP_OK) {
        min_temperature_c = stored_min_temperature;
        max_temperature_c = stored_max_temperature;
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

float esp_temperature_control_get_min_temperature(void)
{
    float temperature = ESP_TEMPERATURE_CONTROL_DEFAULT_MIN_C;

    ensure_temp_lock();
    if (s_temp_lock != NULL) {
        xSemaphoreTake(s_temp_lock, portMAX_DELAY);
        temperature = min_temperature;
        xSemaphoreGive(s_temp_lock);
    }

    return temperature;
}

float esp_temperature_control_get_max_temperature(void)
{
    float temperature = ESP_TEMPERATURE_CONTROL_DEFAULT_MAX_C;

    ensure_temp_lock();
    if (s_temp_lock != NULL) {
        xSemaphoreTake(s_temp_lock, portMAX_DELAY);
        temperature = max_temperature;
        xSemaphoreGive(s_temp_lock);
    }

    return temperature;
}

esp_err_t esp_temperature_control_set_thresholds(float min_temperature_c,
                                                 float max_temperature_c)
{
    return apply_thresholds(min_temperature_c, max_temperature_c, true);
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

    float next_max_temperature = max_temperature;

    if (min_temperature_c >= next_max_temperature) {
        if (s_temp_lock != NULL) {
            xSemaphoreGive(s_temp_lock);
        }
        return ESP_ERR_INVALID_ARG;
    }

    if (s_temp_lock != NULL) {
        xSemaphoreGive(s_temp_lock);
    }

    return apply_thresholds(min_temperature_c, next_max_temperature, true);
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

    float next_min_temperature = min_temperature;

    if (max_temperature_c <= next_min_temperature) {
        if (s_temp_lock != NULL) {
            xSemaphoreGive(s_temp_lock);
        }
        return ESP_ERR_INVALID_ARG;
    }

    if (s_temp_lock != NULL) {
        xSemaphoreGive(s_temp_lock);
    }

    return apply_thresholds(next_min_temperature, max_temperature_c, true);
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