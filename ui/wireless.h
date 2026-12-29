#pragma once
#include <stdbool.h>
#include <stdint.h>

#ifdef WATCH206_MQTT
#include "mq_view.h"
#endif
enum { NETWORK_LIMIT=12 };
typedef enum { NET_OFF, NET_SCAN, NET_LIST, NET_JOIN, NET_UP, NET_AP, NET_FAILED, NET_ERROR } net_phase;
typedef enum { BLE_OFF, BLE_BOOT, BLE_READY, BLE_LINK, BLE_FAILED } ble_phase;
typedef enum { IOS_IDLE, IOS_PAIR, IOS_AUTH, IOS_DISCOVER, IOS_WAIT, IOS_SYNC, IOS_REPAIR } ios_phase;
typedef struct {
    char ssid[33];
    int8_t rssi;
} watch_ap;
typedef struct {
#ifdef WATCH206_MQTT
    mq_view mq;
#endif
    net_phase wifi;
    ble_phase ble;
#ifdef WATCH206_IOS
    ios_phase ios;
    unsigned pin,quick_code;
    int lan_state; // -1 unavailable, 0 off, 1 pairing, 2 connected, 3 quick pairing
    char lan_code[33];
    bool bonded;
#endif
    char ssid[33],ip[16],device[20];
    bool remembered;
    int count;
    watch_ap aps[NETWORK_LIMIT];
} wireless_state;
typedef struct {
    enum { NET_NONE, NET_STOP, NET_SEARCH, NET_CONNECT, NET_MANUAL, NET_FORGET } op;
    char ssid[33], password[64];
#ifdef WATCH206_MQTT
    mq_command mq;
#endif
    bool bluetooth;
#ifdef WATCH206_IOS
    bool forget,lan_toggle,quick_page;
    unsigned quick_confirm;
#endif
    unsigned battery;
} wireless_request;

// Both calls run under the LVGL lock. The radio task owns the actual drivers.
void wireless_ui_init(void);
void wireless_refresh_page(void);
void wireless_take(wireless_request *out);
void wireless_publish(const wireless_state *state);
