#include <assert.h>
#include "shell.c"
void ios_dismiss(uint32_t token){(void)token;}
static uint16_t pixels[W*40];
static void flush(lv_display_t *d,const lv_area_t *a,uint8_t *buf){
    (void)a;(void)buf;lv_display_flush_ready(d);
}
static void pump(void){for(int i=0;i<20;i++){lv_tick_inc(25);lv_timer_handler();}}
static lv_obj_t *find_label(lv_obj_t *p,const char *str){
    if(lv_obj_check_type(p,&lv_label_class) && !strcmp(lv_label_get_text(p),str))return p;
    for(int i=0;i<lv_obj_get_child_count(p);i++){lv_obj_t *r=find_label(lv_obj_get_child(p,i),str);if(r)return r;}
    return NULL;
}
static lv_indev_t *finger;static lv_point_t point;static bool pressed;
static void read_finger(lv_indev_t *d,lv_indev_data_t *e){(void)d;e->point=point;e->state=pressed?LV_INDEV_STATE_PRESSED:LV_INDEV_STATE_RELEASED;}
static void tap_text(const char *str){
    pump();lv_obj_t *l=find_label(root,str);assert(l);
    lv_obj_t *row=lv_obj_get_parent(l);assert(lv_obj_has_flag(row,LV_OBJ_FLAG_CLICKABLE));
    lv_area_t a;lv_obj_get_coords(row,&a);point=(lv_point_t){(a.x1+a.x2)/2,(a.y1+a.y2)/2};
    pressed=true;lv_tick_inc(20);lv_indev_read(finger);lv_timer_handler();
    pressed=false;lv_tick_inc(20);lv_indev_read(finger);pump();
}
int main(void){
    lv_init();lv_display_t *d=lv_display_create(W,H);
    lv_display_set_buffers(d,pixels,NULL,sizeof pixels,LV_DISPLAY_RENDER_MODE_PARTIAL);lv_display_set_flush_cb(d,flush);
    finger=lv_indev_create();lv_indev_set_type(finger,LV_INDEV_TYPE_POINTER);lv_indev_set_read_cb(finger,read_finger);
    watch_data model={.month=12,.day=27,.hour=10,.minute=28,.battery=75,.quota=-1};
    battery_monitor_init();battery_monitor_sample(1,1798108200000ull,75,3700,BAT_DISCHARGE,false,false,true,0);
    watch_init(&model);wireless_ui_init();watch_show(SETTINGS);pump();
    tap_text("电池");assert(section==BAT_SETTINGS && find_label(root,"3700 mV"));
    tap_text("省电模式");assert(system_saver() && system_effective_timeout()==15);
    tap_text("自动息屏");assert(section==TIMEOUT);
    tap_text("30 秒");assert(section==BAT_SETTINGS && system_effective_timeout()==15);
    tap_text("省电模式");assert(!system_saver() && system_effective_timeout()==30);
    tap_text("息屏常显 AOD");assert(power_aod_enabled());
    tap_text("记录间隔");assert(battery_monitor_interval()==15);
    tap_text("电量监控");assert(!battery_monitor_enabled() && battery_monitor_status()==BAT_TF_NO_CARD);
    assert(find_label(root,"请插入 TF 卡"));
    watch_back();pump();assert(watch_current()==SETTINGS && !section);
    assert(lv_mem_test()==LV_RESULT_OK);
    puts("PASS Settings > Battery > saver, timeout, AOD, monitoring switch, back navigation");
}
