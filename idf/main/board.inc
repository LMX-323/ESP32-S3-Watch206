// Watch206 QSPI panel and shared I2C bus. RTC and battery access is read-only.
#include "bsp/touch.h"
#include "esp_lvgl_port.h"
#include "esp_lcd_panel_ops.h"
#include "esp_app_desc.h"
#include "driver/i2c_master.h"
#include <sys/time.h>
#include <stdlib.h>

#define TAG "watch206"
#include "display_perf.inc"
#ifndef WATCH206_DMA_ROWS
#define WATCH206_DMA_ROWS 40
#endif
static lv_indev_t *input;
#if defined(WATCH206_PANEL_BLANK) || defined(WATCH206_PANEL_SLEEP)
static esp_lcd_panel_handle_t display_panel;
#endif
#ifdef WATCH206_PANEL_SLEEP
static esp_lcd_panel_io_handle_t display_io;
#endif
static i2c_master_dev_handle_t pmic;
static unsigned frames, presses;
#ifdef WATCH206_SMOOTH
static uint32_t screen_time_ms(void){return (uint32_t)(esp_timer_get_time()/1000);}
#endif
static void rendered(lv_event_t *e){(void)e;frames++;}
#if defined(WATCH206_SMOOTH) && !defined(WATCH206_DISABLE_COMPOSITOR)
extern bool gesture_navigating(void);
static void pace_slide(lv_event_t *e){
    static uint32_t start;
    if(lv_event_get_code(e)==LV_EVENT_RENDER_START)start=lv_tick_get();
    // esp_lvgl_port 2.9.3 yields a tick, then waits at least one more
    // for events. If the next refresh is already due, signal that wait.
    // Never force a refresh or wake the task for an idle display.
    else if(gesture_navigating() && lv_tick_elaps(start)>=LV_DEF_REFR_PERIOD)
        lvgl_port_task_wake(LVGL_PORT_EVENT_USER,NULL);
}
#endif
static void align_area(lv_event_t *e){
    lv_area_t *a=lv_event_get_param(e);
    a->x1&=~1;a->x2|=1;
    a->y1&=~1;a->y2|=1;
}
static void panel_start(void){
    lvgl_port_cfg_t port=ESP_LVGL_PORT_INIT_CONFIG();
    port.task_stack=12288;
#ifdef WATCH206_SMOOTH
    port.task_affinity=1; // leave Wi-Fi and protocol tasks on core 0
#endif
    ESP_ERROR_CHECK(lvgl_port_init(&port));
    esp_lcd_panel_handle_t panel;
    esp_lcd_panel_io_handle_t io;
    enum { PIXELS=BSP_LCD_H_RES*WATCH206_DMA_ROWS };
    bsp_display_config_t config={.max_transfer_sz=PIXELS*2};
    ESP_ERROR_CHECK(bsp_display_new(&config,&panel,&io));
#if defined(WATCH206_PANEL_BLANK) || defined(WATCH206_PANEL_SLEEP)
    display_panel=panel;
#endif
#ifdef WATCH206_PANEL_SLEEP
    display_io=io;
#endif
    ESP_ERROR_CHECK(bsp_display_brightness_set(0));
    esp_lcd_touch_handle_t sensor;
    ESP_ERROR_CHECK(bsp_touch_new(NULL,&sensor));
    // SPI panel IO signals transfer completion. RGB VSYNC callbacks
    // are invalid for this panel, even on an RGB-capable S3.
    lvgl_port_display_cfg_t display={
        .io_handle=io,.panel_handle=panel,.buffer_size=PIXELS,.double_buffer=true,
        .hres=BSP_LCD_H_RES,.vres=BSP_LCD_V_RES,.color_format=LV_COLOR_FORMAT_RGB565,
        .flags={.buff_dma=true,.swap_bytes=true}
    };
    // Keep the first frame locked until app_main mounts the watch face.
    ESP_ERROR_CHECK(lvgl_port_lock(0)?ESP_OK:ESP_FAIL);
#ifdef WATCH206_SMOOTH
    // Only stop the redundant 5 ms tick source. Keep LVGL timer handling,
    // the port's recursive lock and its interrupt-driven task wakeups.
    lv_tick_set_cb(screen_time_ms);
    esp_err_t stopped=lvgl_port_stop();
    lv_timer_enable(true);
    if(stopped!=ESP_OK)ESP_LOGW(TAG,"LVGL tick fallback: %s",esp_err_to_name(stopped));
#endif
    lv_display_t *screen=lvgl_port_add_disp(&display);
    ESP_ERROR_CHECK(screen?ESP_OK:ESP_FAIL);
    lv_display_add_event_cb(screen,align_area,LV_EVENT_INVALIDATE_AREA,NULL);
    lv_display_add_event_cb(screen,rendered,LV_EVENT_REFR_READY,NULL);
#if defined(WATCH206_SMOOTH) && !defined(WATCH206_DISABLE_COMPOSITOR)
    lv_display_add_event_cb(screen,pace_slide,LV_EVENT_RENDER_START,NULL);
    lv_display_add_event_cb(screen,pace_slide,LV_EVENT_RENDER_READY,NULL);
#endif
    lvgl_port_touch_cfg_t touch={.disp=screen,.handle=sensor};
    input=lvgl_port_add_touch(&touch);
    ESP_ERROR_CHECK(input?ESP_OK:ESP_FAIL);
}
static i2c_master_dev_handle_t sensor_at(unsigned addr){
    i2c_master_dev_handle_t dev=NULL;
    i2c_device_config_t cfg={.dev_addr_length=I2C_ADDR_BIT_LEN_7,.device_address=addr,.scl_speed_hz=400000};
    if(i2c_master_bus_add_device(bsp_i2c_get_handle(),&cfg,&dev)!=ESP_OK)return NULL;
    return dev;
}
static bool reg_read(i2c_master_dev_handle_t dev,uint8_t reg,uint8_t *result,size_t len){
    return dev && i2c_master_transmit_receive(dev,&reg,1,result,len,40)==ESP_OK;
}
#ifdef WATCH206_UNUSED_RAILS
static bool pmic_mask_off(uint8_t reg,uint8_t mask){
    uint8_t before,after;
    if(!reg_read(pmic,reg,&before,1))return false;
    uint8_t value=before & (uint8_t)~mask;
    if(value==before)return true;
    uint8_t msg[]={reg,value};
    if(i2c_master_transmit(pmic,msg,sizeof msg,40)==ESP_OK &&
       reg_read(pmic,reg,&after,1) && after==value)return true;
    // Best-effort restore on readback failure; masks cover NC outputs only.
    msg[1]=before;
    i2c_master_transmit(pmic,msg,sizeof msg,40);
    return false;
}
static void unused_rails_init(void){
    if(!pmic)return;
    // Board schematic V1.0, AXP2101 DCDC2-4; ALDO4/BLDO/CPU/DLDO only.
    bool ok=pmic_mask_off(0x80,0x0e) && pmic_mask_off(0x90,0xf8) && pmic_mask_off(0x91,0x01);
    ESP_LOGI(TAG,"S4 unused rail verification: %s",ok?"OK":"FAIL");
}
#endif
static unsigned battery_level(void){
    uint8_t s,g,p;
    if(reg_read(pmic,0,&s,1) && (s&8) && reg_read(pmic,0x18,&g,1) && (g&8) &&
       reg_read(pmic,0xa4,&p,1) && p<=100)return p;
    return 101;
}
static int bcd(uint8_t x){return (x>>4)*10+(x&15);}
static bool rtc_load(void){
    i2c_master_dev_handle_t clock=sensor_at(0x51);
    uint8_t b[7];
    bool ok=reg_read(clock,4,b,sizeof b);
    if(clock)i2c_master_bus_rm_device(clock);
    if(!ok || (b[0]&128))return false;
    for(int i=0;i<7;i++)if((b[i]&15)>9 || (b[i]>>4)>9)return false;
    struct tm c={.tm_sec=bcd(b[0]),.tm_min=bcd(b[1]),.tm_hour=bcd(b[2]),
        .tm_mday=bcd(b[3]),.tm_mon=bcd(b[5])-1,.tm_year=100+bcd(b[6])};
    struct tm before=c;
    time_t t=mktime(&c);
    if(t<1704067200 || before.tm_mon!=c.tm_mon || before.tm_mday!=c.tm_mday ||
       before.tm_hour!=c.tm_hour || before.tm_min!=c.tm_min || before.tm_sec!=c.tm_sec)return false;
    struct timeval tv={.tv_sec=t};
    return settimeofday(&tv,NULL)==0;
}
static void sensors_start(void){
    setenv("TZ","CST-8",1);tzset();
    if(!rtc_load())ESP_LOGW(TAG,"RTC invalid, using fallback time");
    pmic=sensor_at(0x34);
    uint8_t id;
    if(!reg_read(pmic,3,&id,1) || id!=0x4a){
        ESP_LOGW(TAG,"AXP2101 unavailable");
        if(pmic)i2c_master_bus_rm_device(pmic);
        pmic=NULL;
    }
}
