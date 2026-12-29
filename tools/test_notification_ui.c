/* Same LVGL entry path as quick-ui.ps1; build instead of test_quick_ui.c. */
#include <assert.h>
#include "shell.c"
#include "ancs.h"
void ios_dismiss(uint32_t token){(void)token;}
static uint16_t pixels[W*40], screen[H][W];
static lv_indev_t *finger;
static lv_point_t point;
static bool pressed;
static notification_prefs saved;
static bool saved_valid;
static size_t read_prefs(unsigned key,void *dst,size_t cap){
    if(key!=26 || !saved_valid || cap<sizeof saved)return 0;
    memcpy(dst,&saved,sizeof saved);return sizeof saved;
}
static bool write_prefs(unsigned key,const void *src,size_t n){
    if(key==26 && n==sizeof saved){memcpy(&saved,src,n);saved_valid=true;}
    return true;
}
static void flush(lv_display_t *d,const lv_area_t *a,uint8_t *buf){
    int n=a->x2-a->x1+1;
    for(int y=a->y1;y<=a->y2;y++){memcpy(&screen[y][a->x1],buf,(size_t)n*2);buf+=n*2;}
    lv_display_flush_ready(d);
}
static void pump(void){for(unsigned i=0;i<20;i++){lv_tick_inc(25);lv_timer_handler();}}
static lv_obj_t *find_label(lv_obj_t *o,const char *text){
    if(lv_obj_check_type(o,&lv_label_class) && !strcmp(lv_label_get_text(o),text))return o;
    for(int i=0;i<lv_obj_get_child_count(o);i++){
        lv_obj_t *found=find_label(lv_obj_get_child(o,i),text);
        if(found)return found;
    }
    return NULL;
}
static void read_finger(lv_indev_t *dev,lv_indev_data_t *e){
    (void)dev;e->point=point;e->state=pressed?LV_INDEV_STATE_PRESSED:LV_INDEV_STATE_RELEASED;
}
static void tap_text(const char *text){
    pump();lv_obj_t *l=find_label(root,text);assert(l);
    lv_obj_t *row=lv_obj_get_parent(l);assert(lv_obj_has_flag(row,LV_OBJ_FLAG_CLICKABLE));
    lv_area_t a;lv_obj_get_coords(row,&a);point=(lv_point_t){(a.x1+a.x2)/2,(a.y1+a.y2)/2};
    pressed=true;lv_tick_inc(30);lv_indev_read(finger);lv_timer_handler();
    pressed=false;lv_tick_inc(30);lv_indev_read(finger);lv_timer_handler();pump();
}
static void capture(const char *path){
    FILE *f=fopen(path,"wb");assert(f);assert(fwrite(screen,1,sizeof screen,f)==sizeof screen);fclose(f);
}
static bool add_app(const char *bundle,unsigned uid,uint8_t flags){
    phone_event e={.session=phone_session(),.uid=uid,.sequence=uid,.action=PHONE_ADD,
        .category=4,.category_count=1,.flags=flags,.app=bundle,.title="test",
        .source="test",.body="notice"};
    return phone_receive(&e);
}
int main(void){
    lv_init();
    lv_display_t *d=lv_display_create(W,H);
    lv_display_set_buffers(d,pixels,NULL,sizeof pixels,LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(d,flush);
    finger=lv_indev_create();lv_indev_set_type(finger,LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(finger,read_finger);
    svc_bind((svc_platform){.read=read_prefs,.write=write_prefs});
    watch_data m={.battery=80,.hour=12,.day=29,.month=12,.quota=-1};
    watch_init(&m);
    wireless_ui_init();
    opt.bt=true;notices_connect(true);watch_show(HOME);pump();
    watch_sleep(true);assert(add_app("com.tencent.mqq",1,0));
    assert(watch_asleep() && system_unread()==1 && !notice_at(0)->attention);
    assert(add_app("com.openai.chat",2,0) && watch_asleep() && system_unread()==2);
    assert(add_app("com.tencent.xin",3,1) && watch_asleep() && system_unread()==3);
    assert(add_app("com.tencent.xin",4,4) && watch_asleep() && system_unread()==3);
    assert(add_app("com.tencent.xin",5,0) && !watch_asleep() && notice_at(0)->attention);
    watch_sleep(true);assert(!add_app("com.tencent.xin",5,0) && watch_asleep());
    notice_lock(true);assert(add_app("com.tencent.xin",6,0) && watch_asleep());
    notice_lock(false);opt.dnd=true;
    assert(add_app("com.tencent.xin",7,0) && watch_asleep());opt.dnd=false;
    watch_sleep(false);watch_show(SETTINGS);pump();
    capture("local/notify-settings-root.raw");
    tap_text("通知设置");assert(section==NOTIFY_SETTINGS);
    capture("local/notify-settings-policy.raw");
    tap_text("QQ");
    assert(notices_mode(NOTIFY_QQ)==NOTIFY_OFF && saved_valid);
    notices_policy_init();assert(notices_mode(NOTIFY_QQ)==NOTIFY_OFF);
    assert(!add_app("com.tencent.mqq",8,0));
    tap_text("QQ");
    assert(notices_mode(NOTIFY_QQ)==NOTIFY_ACTIVE);
    watch_sleep(true);assert(add_app("com.tencent.mqq",9,0) && !watch_asleep());
    notices_connect(false);notices_connect(true);
    watch_sleep(true);assert(ancs_key('N')&&watch_asleep());
    assert(ancs_key('E')&&!watch_asleep());
    puts("PASS notification UI: quiet unread, flags, WeChat wake, duplicate, DND, lock and settings persistence");
}
