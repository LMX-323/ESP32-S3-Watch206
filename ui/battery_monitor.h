#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

enum { BAT_HISTORY=96, BAT_UNKNOWN=101 };
typedef enum { BAT_STATE_UNKNOWN, BAT_DISCHARGE, BAT_CHARGING, BAT_FULL, BAT_EXTERNAL } bat_state;
typedef struct {
    uint32_t quarter; // UTC Unix 15-minute bucket; 0 = unavailable
    uint16_t mv;      // 0 = unavailable
    uint8_t percent,state;
} battery_point;
typedef struct {
    unsigned percent,mv,state;
    uint64_t screen_on_ms,screen_off_ms,screen_aod_ms,light_sleep_ms;
    uint64_t radio_wifi_ms,radio_ble_ms;
    unsigned screen_wakes;
    bool light_supported,estimate_valid;
    unsigned rate_tenths,remaining_minutes; // %/h x10; minutes (estimated)
} battery_metrics;

typedef enum { BAT_TF_OFF, BAT_TF_PENDING, BAT_TF_READY, BAT_TF_BUSY, BAT_TF_NO_CARD, BAT_TF_ERROR } bat_tf_state;
enum { BAT_CSV_CAP=2048 };
// TF backend: called from UI only; storage operation runs on music worker.
bool battery_tf_request(const char *csv);
bat_tf_state battery_tf_result(void);
bool battery_tf_busy(void);
void battery_monitor_init(void);
bat_tf_state battery_monitor_status(void);
bool battery_monitor_requested(void);
unsigned battery_monitor_interval(void);
void battery_monitor_cycle_interval(void);
bool battery_monitor_enabled(void);
void battery_monitor_enable(bool on,uint64_t now);
void battery_panel_refresh(void);
void battery_monitor_screen(uint64_t now,bool lit,bool aod);
void battery_monitor_sample(uint64_t now,uint64_t wall,unsigned percent,unsigned mv,
                           bat_state state,bool wifi,bool ble,bool light_supported,uint32_t light_ms);
battery_metrics battery_monitor_metrics(uint64_t now);
bool battery_monitor_history(unsigned ago,battery_point *point);
unsigned battery_radio_flags(void); // connected radio flags from UI
