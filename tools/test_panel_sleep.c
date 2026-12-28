// Mock physical peripheral and LVGL scheduling; no claim of board validation.
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <stdatomic.h>
#include <stdio.h>
#include "watch.h"
typedef int esp_err_t;
typedef struct { bool paused; unsigned delay; } lv_timer_t;
typedef struct { int unused; } lv_display_t;
#define ESP_OK 0
#define ESP_FAIL -1
#define pdMS_TO_TICKS(n) (n)
#define TAG "mock"
#define ESP_LOGE(...) (void)0
static lv_timer_t timer_record, refresher;
static lv_display_t display;
static int display_io,display_panel;
static bool saver=true, asleep=true, held=false;
static bool invalidation=true;
static unsigned freeze_count,unfreeze_count,invalidations,cmd_calls,reset_count,init_count,gap_count,display_on_count;
static unsigned last_cmd, fail_cmd;
static unsigned brightness;
static esp_err_t esp_lcd_panel_io_tx_param(int io,unsigned cmd,const void *p,size_t n){
    (void)io;(void)p;(void)n;
    assert((cmd&0xff000000)==0x02000000u);
    last_cmd=(cmd>>8)&255;
    cmd_calls++;
    if(fail_cmd==last_cmd){fail_cmd=0;return ESP_FAIL;}
    return ESP_OK;
}
static esp_err_t esp_lcd_panel_reset(int p){(void)p;reset_count++;return ESP_OK;}
static esp_err_t esp_lcd_panel_init(int p){(void)p;init_count++;return ESP_OK;}
static esp_err_t esp_lcd_panel_set_gap(int p,int x,int y){(void)p;assert(x==0x16 && y==0);gap_count++;return ESP_OK;}
static esp_err_t esp_lcd_panel_disp_on_off(int p,bool on){(void)p;assert(on);display_on_count++;return ESP_OK;}
static esp_err_t bsp_display_brightness_set(unsigned n){brightness=n;return ESP_OK;}
static const char *esp_err_to_name(int e){(void)e;return "mock";}
static void screen_power(bool on){held=on;}
bool system_saver(void){return saver;}
bool watch_asleep(void){return asleep;}
power_mode power_state(void){return asleep?P_SLEEP:P_ACTIVE;}
static lv_display_t *lv_display_get_default(void){return &display;}
static lv_timer_t *lv_display_get_refr_timer(lv_display_t *d){assert(d==&display);return &refresher;}
static void lv_display_enable_invalidation(lv_display_t *d,bool en){
    assert(d==&display);assert(en!=invalidation);invalidation=en;
    if(en)unfreeze_count++;else freeze_count++;
}
static void *lv_screen_active(void){return &display;}
static void lv_obj_invalidate(void *p){assert(p==&display);invalidations++;}
static void lv_timer_pause(lv_timer_t *t){t->paused=true;}
static void lv_timer_resume(lv_timer_t *t){t->paused=false;}
static void lv_timer_ready(lv_timer_t *t){(void)t;}
static void lv_timer_reset(lv_timer_t *t){(void)t;}
static void lv_timer_set_period(lv_timer_t *t,unsigned n){t->delay=n;}
static lv_timer_t *lv_timer_create(void (*cb)(lv_timer_t*),unsigned n,void *arg){(void)cb;(void)arg;timer_record.delay=n;return &timer_record;}
static void vTaskDelay(unsigned n){assert(n==120);}
#include "panel_sleep.inc"
int main(void){
 panel_schedule(true);
 assert(panel_sleep_pending && !timer_record.paused && timer_record.delay==30000);
 panel_schedule(true);assert(panel_sleep_pending);
 panel_schedule(false);assert(!panel_sleep_pending && timer_record.paused);
 asleep=false;panel_enter(&timer_record);assert(cmd_calls==0 && invalidation);
 asleep=true;panel_schedule(true);panel_enter(&timer_record);
 assert(panel_dormant && !invalidation && refresher.paused && last_cmd==0x10 && !held);
 assert(atomic_load(&panel_sleeps)==1 && freeze_count==1);
 panel_schedule(true);assert(!panel_sleep_pending);
 asleep=false;panel_resume();
 assert(!panel_dormant && invalidation && !refresher.paused && last_cmd==0x29 && held);
 assert(atomic_load(&panel_wakes)==1 && unfreeze_count==1 && invalidations==1);
 panel_resume();assert(atomic_load(&panel_wakes)==1);
 asleep=true;panel_schedule(true);fail_cmd=0x10;panel_enter(&timer_record);
 assert(!panel_dormant && invalidation && !held && brightness==0 && atomic_load(&panel_errors)==1);
 panel_schedule(true);panel_enter(&timer_record);asleep=false;fail_cmd=0x11;panel_resume();
 assert(reset_count==1 && init_count==1 && gap_count==1 && display_on_count==1);
 assert(invalidation && !panel_dormant && atomic_load(&panel_errors)==2);
 assert(freeze_count==unfreeze_count);
 puts("PASS delayed panel sleep, cancel, freeze/thaw, wake, failed SLPIN, reset fallback");
}
