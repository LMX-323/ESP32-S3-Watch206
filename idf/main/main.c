#include "bsp/esp-bsp.h"
#include "bsp/display.h"
#include "watch.h"
#include "power_policy.h"
#include "battery_monitor.h"
#ifdef WATCH206_IOS
#include <stdatomic.h>
static atomic_uint slept, sleep_ms;
#endif
#include "lvgl.h"
#include "nvs_flash.h"
#include "nvs.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include <stdio.h>
#include <time.h>
#ifdef WATCH206_SMOOTH
#include "esp_pm.h"
#endif

#include "board.inc"
#include "driver/gpio.h"

static esp_timer_handle_t motor_timer;
static void motor_stop(void *arg){
    (void)arg;
    gpio_set_level(GPIO_NUM_18,0);
}
static void motor_init(void){
    esp_timer_create_args_t args={.callback=motor_stop,.name="motor_off"};
    if(gpio_set_level(GPIO_NUM_18,0)!=ESP_OK ||
       gpio_set_direction(GPIO_NUM_18,GPIO_MODE_INPUT_OUTPUT)!=ESP_OK ||
       esp_timer_create(&args,&motor_timer)!=ESP_OK)
        ESP_LOGW("watch206","Motor unavailable");
}
// Called from LVGL. Merge overlapping alerts without extending the pulse.
void board_vibrate(void){
    if(!motor_timer || esp_timer_is_active(motor_timer))return;
    if(gpio_set_level(GPIO_NUM_18,1)==ESP_OK &&
       esp_timer_start_once(motor_timer,180000)!=ESP_OK)motor_stop(NULL);
}
static watch_data live={.battery=101,.quota=-1};
static lv_timer_t *clock_timer,*held_timer,*preference_timer;
#ifdef WATCH206_IOS
static lv_timer_t *idle_touch_timer;

#endif
static nvs_handle_t storage;
static bool ready;
static uint32_t options;
static uint64_t face;
static uint64_t mono_ms(void){return esp_timer_get_time()/1000;}
static uint64_t wall_ms(void){
    time_t t=time(NULL);
    return t>=1704067200?(uint64_t)t*1000:0;
}
static uint64_t civil_ms(void){
    uint64_t wall=wall_ms();
    if(!wall)return 1798108117000ULL+mono_ms();
    time_t t=wall/1000;struct tm local;
    localtime_r(&t,&local);
    struct tm utc;gmtime_r(&t,&utc);
    int days=local.tm_yday-utc.tm_yday;
    if(days>1)days=-1;
    if(days<-1)days=1;
    int offset=days*86400+(local.tm_hour-utc.tm_hour)*3600+(local.tm_min-utc.tm_min)*60;
    return (uint64_t)((int64_t)wall+(int64_t)offset*1000);
}
static size_t load(unsigned key,void *dst,size_t size){
    char name[16];snprintf(name,sizeof name,"slot%u",key);
    return ready && nvs_get_blob(storage,name,dst,&size)==ESP_OK?size:0;
}
static bool save(unsigned key,const void *src,size_t size){
    char name[16];snprintf(name,sizeof name,"slot%u",key);
    return ready && nvs_set_blob(storage,name,src,size)==ESP_OK && nvs_commit(storage)==ESP_OK;
}
static void sample_board(void){
    uint64_t wall=wall_ms();
    time_t t=wall?wall/1000:1798108117+mono_ms()/1000;
    struct tm civil;
    if(wall)localtime_r(&t,&civil);else gmtime_r(&t,&civil);
    live.month=civil.tm_mon+1;live.day=civil.tm_mday;live.weekday=civil.tm_wday;
    live.hour=civil.tm_hour;live.minute=civil.tm_min;live.second=civil.tm_sec;
    static uint64_t next_power;
    if(mono_ms()>=next_power){
        unsigned mv;bat_state state;
        live.battery=battery_level(&mv,&state);
        unsigned radios=battery_radio_flags();
        battery_monitor_sample(mono_ms(),wall,live.battery,mv,state,radios&1,radios&2,
#ifdef WATCH206_IOS
                               true,atomic_load(&sleep_ms)
#else
                               false,0
#endif
        );
        next_power=mono_ms()+30000;
        if(clock_timer)battery_panel_refresh();
    }
}
static void sample(lv_timer_t *timer){
    sample_board();
    watch_update(&live);
    lv_timer_set_period(timer,(watch_needs_seconds()?1:60-live.second)*1000);
}
static void checkpoint(lv_timer_t *timer){
    (void)timer;
    lv_indev_t *dev=input;
    if(dev && lv_indev_get_state(dev)==LV_INDEV_STATE_PRESSED)return;
    if(options!=system_options() && svc_save_preferences(STORE_OPTIONS))options=system_options();
    if(face!=watch_preferences() && svc_save_preferences(STORE_FACE))face=watch_preferences();
}
#ifdef WATCH206_IOS
#include <stdatomic.h>
static esp_pm_lock_handle_t screen_lock;
static bool screen_held;
static atomic_bool network_saving;
static esp_err_t IRAM_ATTR slept_cb(int64_t us,void *arg){
    if(us>0){atomic_fetch_add(&slept,1);atomic_fetch_add(&sleep_ms,(uint32_t)us/1000);}
    return ESP_OK;
}
static void screen_power(bool on){
    if(on==screen_held)return;
    if(on)ESP_ERROR_CHECK(esp_pm_lock_acquire(screen_lock));
    else ESP_ERROR_CHECK(esp_pm_lock_release(screen_lock));
    screen_held=on;
}
// GPIO38 shares an edge-triggered touch ISR. Recheck on the periodic wake
// without replacing that interrupt with a continuously asserted level.
static void idle_touch(lv_timer_t *t){
    if(watch_asleep())lv_indev_read(input);
}
#endif
#ifdef WATCH206_PANEL_SLEEP
#include "panel_sleep.inc"
#endif
static void panel_brightness(unsigned level){
    static unsigned last=101;
    static bool was_asleep;
    bool sleeping=watch_asleep();
#ifdef WATCH206_IOS
    atomic_store(&network_saving,sleeping && !level && system_saver());
#endif
    if(sleeping!=was_asleep){
        was_asleep=sleeping;
        if(preference_timer){
            // Flush changed preferences once on sleep before longer idle checks.
            if(sleeping)checkpoint(preference_timer);
            lv_timer_set_period(preference_timer,sleeping?(system_saver()?10000:5000):1500);
            lv_timer_reset(preference_timer);
        }
#ifdef WATCH206_IOS
        if(idle_touch_timer){
            if(sleeping){lv_timer_reset(idle_touch_timer);lv_timer_resume(idle_touch_timer);}
            else lv_timer_pause(idle_touch_timer);
        }
#endif
    }
#ifdef WATCH206_IOS
    if(level)screen_power(true);
#endif
#ifdef WATCH206_PANEL_SLEEP
    // SLPIN is a separate experimental mode. Restore the display before brightness or draw.
    if(level)panel_resume();
#endif
#ifdef WATCH206_PANEL_BLANK
    // Opt-in physical test, CO5300 DISPOFF/DISPON only. Keep all PMIC rails,
    // GRAM, touch and RTC powered. No SLPIN/reset or forced deep sleep.
    static bool panel_blank;
    if(level && panel_blank){
        if(esp_lcd_panel_disp_on_off(display_panel,true)==ESP_OK)panel_blank=false;
        else ESP_LOGW(TAG,"DISPON failed; restore baseline profile if blank");
    }
#endif
    if(level!=last && bsp_display_brightness_set(level)==ESP_OK)last=level;
#ifdef WATCH206_PANEL_SLEEP
    panel_schedule(level==0 && !last && sleeping && system_saver());
#endif
#ifdef WATCH206_PANEL_BLANK
    if(!level && !last && !panel_blank){
        if(esp_lcd_panel_disp_on_off(display_panel,false)==ESP_OK)panel_blank=true;
        else ESP_LOGW(TAG,"DISPOFF failed");
    }
#endif
#ifdef WATCH206_IOS
#ifdef WATCH206_AOD_LIGHT_SLEEP
    // Experimental AOD lock relaxation; only when the selected mode is AOD.
    if(!last || (power_state()==P_AOD && level==last))screen_power(false);
#else
    if(!last)screen_power(false);
#endif
#endif
}
// FT6146 may stop generating IRQs on a stationary press. Poll until
// release, then let the GPIO interrupt wake LVGL on the next contact.
static void held(lv_timer_t *t){
    if(lv_indev_get_state(input)==LV_INDEV_STATE_PRESSED)lv_indev_read(input);
    if(lv_indev_get_state(input)!=LV_INDEV_STATE_PRESSED)lv_timer_pause(t);
}
static void health(lv_timer_t *t){
    time_t now=time(NULL);struct tm local;localtime_r(&now,&local);
    ESP_LOGI(TAG,"v%s %02d:%02d:%02d battery=%u page=%u face=%u asleep=%u frames=%u touches=%u min_heap=%lu stack=%u",
        esp_app_get_description()->version,local.tm_hour,local.tm_min,local.tm_sec,live.battery,
        watch_current(),watch_face(),watch_asleep(),frames,presses,(unsigned long)esp_get_minimum_free_heap_size(),
        (unsigned)uxTaskGetStackHighWaterMark(NULL));
    if(mono_ms()>60000)lv_timer_delete(t);
}
static void wake(lv_event_t *e){
    presses++;
#ifdef WATCH206_DAILY
    system_input();
#endif
    lv_timer_resume(held_timer);
    lv_timer_ready(clock_timer);
    if(!watch_asleep())return;
    lv_indev_wait_release(lv_event_get_target(e));
    watch_sleep(false);
}
#ifdef WATCH206_DAILY
#include "motion/sensor.inc"
#endif
#if !defined(WATCH206_DAILY) || defined(WATCH206_MCP)
#include "lab.inc"
#endif
void app_main(void){
    motor_init();
#ifdef WATCH206_SMOOTH
    // FreeRTOS holds CPU_MAX while a core is busy. Keep the APB clock stable
    // and USB, touch IRQs and audio available when both cores go idle.
    esp_pm_config_t power={.max_freq_mhz=240,.min_freq_mhz=80,.light_sleep_enable=false};
#ifdef WATCH206_IOS
    ESP_ERROR_CHECK(esp_pm_lock_create(ESP_PM_NO_LIGHT_SLEEP,0,"screen",&screen_lock));
    screen_power(true);
    esp_pm_sleep_cbs_register_config_t cbs={.exit_cb=slept_cb};
    ESP_ERROR_CHECK(esp_pm_light_sleep_register_cbs(&cbs));
    power.light_sleep_enable=true;
#endif
    ESP_ERROR_CHECK(esp_pm_configure(&power));
    ESP_LOGI(TAG,"Smooth DFS 80-240 MHz, LVGL %d ms, tick %d Hz",LV_DEF_REFR_PERIOD,CONFIG_FREERTOS_HZ);
#endif
    // Never erase an existing partition as a recovery strategy.
    ready=nvs_flash_init()==ESP_OK && nvs_open("watch206",NVS_READWRITE,&storage)==ESP_OK;
    if(!ready)ESP_LOGW("watch206","Preferences unavailable");
    panel_start();
    sensors_start();
#ifdef WATCH206_UNUSED_RAILS
    unused_rails_init();
#endif
    svc_bind((svc_platform){mono_ms,wall_ms,load,save,NULL});
    svc_bind_local(civil_ms);
    battery_monitor_init();
#ifdef WATCH206_DAILY
    daily_start();
#endif
    watch_bind_brightness(panel_brightness);
    sample_board();
    watch_init(&live);
    svc_load_preferences(STORE_OPTIONS);
    svc_load_preferences(STORE_FACE);
#ifdef WATCH206_WIRELESS
    wireless_ui_init();
#endif
    options=system_options();face=watch_preferences();
    watch_timer_restore();
    clock_timer=lv_timer_create(sample,1000,NULL);
    sample(clock_timer);
    if(ready)preference_timer=lv_timer_create(checkpoint,1500,NULL);
    held_timer=lv_timer_create(held,LV_DEF_REFR_PERIOD,NULL);
    lv_timer_pause(held_timer);
    lv_indev_add_event_cb(input,wake,LV_EVENT_PRESSED,NULL);
#ifdef WATCH206_IOS
    idle_touch_timer=lv_timer_create(idle_touch,80,NULL);
    if(!watch_asleep())lv_timer_pause(idle_touch_timer);
#endif
    ESP_LOGI(TAG,"Boot %s QSPI 410x502 RTC=%d NVS=%d",esp_app_get_description()->version,wall_ms()!=0,ready);
    lv_timer_create(health,5000,NULL);
    lvgl_port_unlock();
#if !defined(WATCH206_DAILY) || defined(WATCH206_MCP)
    lab_start();
#endif
}
