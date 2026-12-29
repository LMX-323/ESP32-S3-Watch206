/* Same LVGL entry path as quick-ui.ps1; build instead of test_quick_ui.c. */
#include <assert.h>
#include "shell.c"
void ios_dismiss(uint32_t token){(void)token;}
static uint16_t pixels[W*40];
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
    (void)a;(void)buf;lv_display_flush_ready(d);
}
static void pump(void){for(unsigned i=0;i<20;i++){lv_tick_inc(25);lv_timer_handler();}}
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
    shell_command(NOTIFY_SETTINGS);pump();assert(section==NOTIFY_SETTINGS);
    shell_command(NOTIFY_CHOICE+NOTIFY_QQ);pump();
    assert(notices_mode(NOTIFY_QQ)==NOTIFY_OFF && saved_valid);
    notices_policy_init();assert(notices_mode(NOTIFY_QQ)==NOTIFY_OFF);
    assert(!add_app("com.tencent.mqq",8,0));
    shell_command(NOTIFY_CHOICE+NOTIFY_QQ);pump();
    assert(notices_mode(NOTIFY_QQ)==NOTIFY_ACTIVE);
    watch_sleep(true);assert(add_app("com.tencent.mqq",9,0) && !watch_asleep());
    puts("PASS notification UI: quiet unread, flags, WeChat wake, duplicate, DND, lock and settings persistence");
}
