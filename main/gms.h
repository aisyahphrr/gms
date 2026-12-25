#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include "esp_err.h"

typedef struct {
    char ssid[33], wifi_password[65];
    bool static_ip;
    char ip[16], gateway[16], mask[16], dns[16];
    char mqtt_host[97], mqtt_token[161];
    uint16_t mqtt_port;
    uint16_t interval_s;
} gms_settings_t;

typedef struct {
    bool adc_ok[3], loop_ok[3], ewig_ok;
    float volts[3], ma[3], pressure_bar;
    int16_t raw[3];
    uint16_t ewig_raw[2];
    uint32_t uptime_ms;
} gms_measurement_t;

extern gms_settings_t gms_settings;
void gms_store_init(void);
void gms_store_get_ap_password(char out[20]);
bool gms_store_verify_admin(const char *password);
esp_err_t gms_store_change_admin(const char *old_password,const char *new_password);
esp_err_t gms_store_save_wifi(const gms_settings_t *next);
esp_err_t gms_store_save_mqtt(const gms_settings_t *next);
void gms_get_snapshot(gms_measurement_t *out);
bool gms_wifi_online(void);
bool gms_mqtt_online(void);
void gms_get_station_ip(char out[16]);
void gms_get_ap_ssid(char out[40]);
void gms_schedule_restart(void);
void gms_web_start(void);
