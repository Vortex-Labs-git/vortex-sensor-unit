#ifndef MQTT_STATE_FN_H
#define MQTT_STATE_FN_H

#include "mqtt_client_fn.h"
#include "log_fn/device_log.h"


void mqtt_handle_cmd_data(const char *data);
void mqtt_handle_topic(const char *data);

cJSON* create_sensorunit_status();
cJSON* create_sensorunit_state_data();

cJSON* create_sensorunit_log(const DeviceLogEntry *entry);

#endif