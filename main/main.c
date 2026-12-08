
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"
#include "esp_mac.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif_net_stack.h"
#include "esp_netif.h"
#include "nvs_flash.h"

#include "time_fn/time_func.h"
#include "eeprom_fn/id_storage.h"
#include "eeprom_fn/wifi_storage.h"
#include "eeprom_fn/sensor_config.h"
#include "wifi_fn/vortex_wifi.h"
#include "sensor_fn/external_sensor.h"
#include "sensor_fn/sensor_process.h"
#include "wifi_supervisor.h"
#include "log_fn/device_log.h"
#include "log_fn/log_task.h"



static const char *TAG_MAIN = "MAIN LOOP";

/**
 * @brief Mutex to protect sensor-related operations
 */
SemaphoreHandle_t InbuildsensorMutex = NULL;
SemaphoreHandle_t ExternalsensorMutex = NULL;



/* ======================================================================== */
/* ================================ MAIN ================================== */
/* ======================================================================== */

void app_main(void)
{

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    
    // NVS Init
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
      ESP_ERROR_CHECK(nvs_flash_erase());
      ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    // Device log: keeps unsent logs from before a restart, logs the restart reason
    device_log_init();

    id_storage_load();

#if CONFIG_DEVICE_ID_RESET
    id_storage_restore_default();
#endif

#if CONFIG_ESP_WIFI_STA_MODE_RESET
    wifi_storage_restore_default();
#endif

#if CONFIG_SENSOR_CONFIG_RESET
    sensor_config_restore_default();
#endif


    InbuildsensorMutex = xSemaphoreCreateMutex();
    if (InbuildsensorMutex == NULL) {
        ESP_LOGE(TAG_MAIN, "Failed to create InbuildsensorMutex");
        return;
    }

    ExternalsensorMutex = xSemaphoreCreateMutex();
    if (ExternalsensorMutex == NULL) {
        ESP_LOGE(TAG_MAIN, "Failed to create ExternalsensorMutex");
        return;
    }


    wifi_storage_load();
    sensor_config_load();

    
    init_sensor_unit();

    log_task_start();


    wifi_init_smart_mode();

    xTaskCreate( obtain_time, "obtain_time", 4096, NULL, 5, NULL);

    xTaskCreate( external_sensor_task, "external_sensor_task", 4096, NULL, 5, NULL);

    xTaskCreate( aht10_sensor_task, "aht10_sensor_task", 4096, NULL, 5, NULL);

    wifi_supervisor_start();
}
