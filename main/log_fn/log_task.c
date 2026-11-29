/**
 * @file log_task.c
 * @brief Device log task: logs sensor errors once and sends the log to the server
 *
 * Every LOG_TASK_PERIOD_MS:
 *  1. Error watch - each sensor has its own error_msg (AHT10 for S00/S01,
 *     and S02..S07). A new error text is logged once, with the sensor id.
 *     A sensor must stay error-free for ERROR_REARM_SEC before the same
 *     error is logged again, so a sensor that flips between error and OK
 *     (loose wire) is logged once, not on every flip.
 *  2. Send - while MQTT is connected, unsent entries go out through the
 *     normal publisher on .../error. An entry is removed only after it
 *     was handed to MQTT; otherwise it waits (also across a restart).
 */

#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_log.h"
#include "cJSON.h"

#include "global_fn/global_var.h"
#include "sensor_fn/external_sensor.h"
#include "mqtt_fn/mqtt_client_fn.h"
#include "mqtt_fn/mqtt_state_fn.h"
#include "log_fn/device_log.h"
#include "log_fn/log_task.h"

#define LOG_TASK_PERIOD_MS   1000
#define LOG_SEND_PER_CYCLE   5
#define ERROR_REARM_SEC      60
#define ERROR_SLOTS          7      /* 0 = built-in AHT10 (S00/S01), 1..6 = S02..S07 */

static const char *TAG = "LOG_TASK";

typedef struct {
    char       logged[100];         /* last logged error, "" = next error is logged */
    TickType_t clear_since;         /* when the error went away, 0 = not cleared    */
} ErrorSlot;

static ErrorSlot slots[ERROR_SLOTS];


/* Current error text and label ("S04 Moisture") of one sensor slot */
static void read_slot(int i, char *error, size_t error_len, char *label, size_t label_len) {
    if (i == 0) {
        xSemaphoreTake(InbuildsensorMutex, portMAX_DELAY);
        strlcpy(error, aht10Sensor.error_msg, error_len);
        xSemaphoreGive(InbuildsensorMutex);
        strlcpy(label, "S00/S01 AHT10", label_len);
        return;
    }

    xSemaphoreTake(ExternalsensorMutex, portMAX_DELAY);
    const SensorS *s = &sensorMap.sensorS[i - 1];
    strlcpy(error, s->error_msg, error_len);
    if (s->type != SENSOR_NONE) {
        snprintf(label, label_len, "%s %s", s->sensor_id, sensor_type_to_string(s->type));
    } else {
        strlcpy(label, s->sensor_id, label_len);
    }
    xSemaphoreGive(ExternalsensorMutex);
}


static void log_watch_errors(void) {
    TickType_t now = xTaskGetTickCount();

    for (int i = 0; i < ERROR_SLOTS; i++) {
        ErrorSlot *slot = &slots[i];
        char error[sizeof(slot->logged)];
        char label[32];

        read_slot(i, error, sizeof(error), label, sizeof(label));

        if (error[0] != '\0') {
            slot->clear_since = 0;
            if (strcmp(error, slot->logged) != 0) {
                DLOG_ERROR("%s: %s", label, error);
                strlcpy(slot->logged, error, sizeof(slot->logged));
            }
        } else if (slot->logged[0] != '\0') {
            if (slot->clear_since == 0) {
                slot->clear_since = now ? now : 1;
            } else if ((now - slot->clear_since) / configTICK_RATE_HZ >= ERROR_REARM_SEC) {
                slot->logged[0]   = '\0';
                slot->clear_since = 0;
            }
        }
    }
}


static void log_send_pending(void) {
    if (!mqtt_is_connected()) return;

    DeviceLogEntry entry;
    for (int i = 0; i < LOG_SEND_PER_CYCLE && device_log_peek(&entry); i++) {
        cJSON *json = create_sensorunit_log(&entry);
        bool sent = (json != NULL) && mqtt_publish_message("error", json);
        cJSON_Delete(json);

        if (!sent) return;      /* keep it, retry next cycle */
        device_log_drop();
    }
}


static void log_task(void *pvParameters) {
    (void) pvParameters;

    while (1) {
        log_watch_errors();
        log_send_pending();
        vTaskDelay(pdMS_TO_TICKS(LOG_TASK_PERIOD_MS));
    }
}


void log_task_start(void) {
    static bool started = false;
    if (started) return;
    started = true;

    if (xTaskCreate(log_task, "log_task", 4096, NULL, tskIDLE_PRIORITY + 1, NULL) != pdPASS) {
        ESP_LOGE(TAG, "Failed to create log task");
    }
}
