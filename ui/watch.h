#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef enum { HOME, ACTIVITY, TIMER, CODEX, LAUNCHER, PICKER, EDITOR, ENERGY, CONTROL, CARDS, INBOX, SETTINGS, MESSAGE, CONFIRM, STOPWATCH, ALARMS, POMODORO, MONTH_VIEW,
#ifdef WATCH206_MUSIC
    MUSIC, TRANSFER,
#endif
    PAGE_COUNT } watch_page;
typedef struct {
    int month, day, weekday, hour, minute, second; // Sunday = 0
    unsigned steps, goal, battery;
    int quota; // -1 if unavailable
    bool done, demo;
} watch_data;

void watch_init(const watch_data *data);
void watch_update(const watch_data *data);
void watch_show(watch_page page);
watch_page watch_current(void);
void watch_back(void);
void watch_sleep(bool sleep);
bool watch_asleep(void);
bool watch_needs_seconds(void);
int watch_seconds(void);
bool watch_running(void);
uint64_t watch_preferences(void);
bool watch_restore(uint64_t value);
bool watch_select_face(unsigned id);
unsigned watch_face(void);
unsigned watch_slot(unsigned index);
unsigned watch_updates(void);
unsigned watch_timer_events(void);
#ifdef WATCH206_FRAME_TEST
unsigned watch_reused_pixels(void);
bool watch_compositor_enabled(void);
#endif


uint32_t system_options(void);
bool system_restore(uint32_t packed);
void system_input(void);
#ifdef WATCH206_DAILY
void system_wrist(bool raised);
#endif
void system_demo_notice(void);
unsigned system_unread(void);
unsigned system_count(void);
unsigned system_card(void);
bool system_saver(void);
unsigned system_brightness(void);
unsigned system_effective_brightness(void);
unsigned system_effective_timeout(void);
#ifdef WATCH206_MUSIC
unsigned system_volume(void);
#endif

#include "services.h"
bool watch_timer_set(unsigned seconds);
unsigned watch_timer_duration(void);
bool watch_timer_restore(void);
bool watch_timer_checkpoint(void);

typedef enum { P_ACTIVE,P_IDLE,P_SLEEP,P_SAVER,P_CHARGE,P_AOD } power_mode;
typedef enum { WAKE_IDLE,WAKE_TIMEOUT,WAKE_LOCK,WAKE_COUNTDOWN,WAKE_AOD,WAKE_INPUT,WAKE_COUNT } wake_reason;
power_mode power_state(void);
void power_charge(bool on);
bool power_charging(void);
void power_aod(bool on);
bool power_aod_enabled(void);
bool power_lock(unsigned owner,unsigned milliseconds);
bool power_unlock(unsigned owner);
bool power_locked(unsigned owner);
unsigned power_wakes(wake_reason reason);

/* UI thread. NULL means disconnected. Weather validity is owned by the provider. */
void watch_connection(bool wifi,const char *name);
void watch_weather(int condition,int celsius,bool valid); // 1 sun, 2 cloud, 3 rain
const char *watch_weather_drawn(void); // Last drawn Mono label, under LVGL lock

void watch_bind_brightness(void (*apply)(unsigned));
