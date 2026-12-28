#pragma once
#include <stdbool.h>
#include <stdint.h>
enum { SAVER_MAX_BRIGHTNESS=45, SAVER_MAX_TIMEOUT_SEC=15 };
static inline unsigned policy_brightness(unsigned requested,bool saver,bool charging){
    return saver && !charging && requested>SAVER_MAX_BRIGHTNESS?SAVER_MAX_BRIGHTNESS:requested;
}
static inline unsigned policy_timeout(unsigned requested,bool saver){
    return saver && (!requested || requested>SAVER_MAX_TIMEOUT_SEC)?SAVER_MAX_TIMEOUT_SEC:requested;
}
// MQTT receives callbacks and output queue notifications; timed fallbacks are
// retained even if a notification is lost. The connecting/retry cadence is unchanged.
static inline unsigned policy_mqtt_wait(bool saver,bool online,bool pending,bool fault){
    return pending || fault?0:saver && online?5000:500;
}
// Normal mode and busy sessions retain the original latency.
static inline unsigned policy_wireless_poll(bool saver,bool asleep,bool wifi_off,bool ble_off,bool busy){
    return saver && asleep && wifi_off && ble_off && !busy?500:200;
}
