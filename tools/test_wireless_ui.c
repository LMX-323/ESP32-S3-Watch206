/* Desktop LVGL, real pages and commands, synthetic driver responses. */
#include <assert.h>
#include "shell.c"
#ifdef WATCH206_IOS
void ios_dismiss(uint32_t token){(void)token;}
#endif
static void flush_cb(lv_display_t *display,const lv_area_t *area,uint8_t *pixels){
    lv_display_flush_ready(display);
}
static void pump(void){
    for(int k=0;k<5;k++){lv_tick_inc(25);lv_timer_handler();}
}
static void publish(wireless_state *s){
    wireless_publish(s);
    pump();
}
int main(void){
    static uint16_t pixels[W*40];
    lv_init();
    lv_display_t *d=lv_display_create(W,H);
    lv_display_set_buffers(d,pixels,NULL,sizeof pixels,LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(d,flush_cb);
    watch_data model={.month=12,.day=27,.weekday=0,.battery=75};
    watch_init(&model);
    wireless_ui_init();
    wireless_request r;
    wireless_state s={0};
    wireless_take(&r);
    assert(!enabled(0) && !enabled(1) && !r.bluetooth && r.battery==75);
    watch_show(CONTROL);
    shell_command(WIFI);
    wireless_take(&r);
    assert(r.op==NET_SEARCH && !connected(0));
    shell_command(SET_WIFI);
    s.wifi=NET_LIST;
    s.count=2;
    strcpy(s.aps[0].ssid,"房间 WiFi 2.4");
    strcpy(s.aps[1].ssid,"Other network");
    publish(&s);
    assert(watch_current()==SETTINGS && section==SET_WIFI);
    shell_command(AP_FIRST);
    assert(password_field && lv_textarea_get_password_mode(password_field));
    lv_textarea_set_text(password_field,"abc");
    shell_command(JOIN_WIFI);
    wireless_take(&r);
    assert(!r.op && password_field);
    watch_back();
    assert(!password_field && !selected_ap[0] && section==SET_WIFI);
    shell_command(AP_FIRST);
    lv_textarea_set_text(password_field,"aTest!23");
    s.ble=BLE_READY;
    publish(&s);
    assert(password_field && !strcmp(lv_textarea_get_text(password_field),"aTest!23"));
    lv_obj_send_event(lv_obj_get_child(root,lv_obj_get_index(password_hint)+1),LV_EVENT_READY,NULL);
    pump();
    wireless_take(&r);
    assert(r.op==NET_CONNECT && !strcmp(r.ssid,s.aps[0].ssid) && !strcmp(r.password,"aTest!23"));
    assert(!password_field && !outgoing.password[0]);
    s.wifi=NET_UP;
    s.count=0;
    strcpy(s.ssid,s.aps[0].ssid);
    strcpy(s.ip,"192.168.1.4");
    publish(&s);
    assert(connected(0) && !strcmp(connection(0),s.ssid));
#ifdef WATCH206_IOS
    shell_command(LAN_TOGGLE);
    wireless_take(&r);
    assert(r.lan_toggle && !r.op);
    s.lan_state=1;
    strcpy(s.lan_code,"0123456789ABCDEF0123456789ABCDEF");
    publish(&s);
    assert(radios.lan_state==1 && connected(0) && power_locked(LAN_LOCK));
    for(const char *ch="0123456789ABCDEFLN";*ch;ch++){
        lv_font_glyph_dsc_t glyph={0};
        assert(lv_font_get_glyph_dsc(&wrist_21,&glyph,*ch,0));
    }
    s.lan_state=2;
    memset(s.lan_code,0,sizeof s.lan_code);
    publish(&s);
    assert(!radios.lan_code[0] && !power_locked(LAN_LOCK));
    shell_command(LAN_TOGGLE);
    wireless_take(&r);
    assert(r.lan_toggle && !r.op);
    s.lan_state=0;
    publish(&s);
#endif
    shell_command(WIFI);
    wireless_take(&r);
    assert(r.op==NET_STOP && !enabled(0) && !connected(0));
    s=(wireless_state){0};
    publish(&s);
    watch_back();
    assert(watch_current()==CONTROL);
    shell_command(RADIO);
    wireless_take(&r);
    assert(r.bluetooth && !connected(1));
    shell_command(SET_BT);
    strcpy(s.device,"Watch206-ABCD");
    s.ble=BLE_READY;
    publish(&s);
    assert(!connected(1));
    s.ble=BLE_LINK;
    publish(&s);
    assert(connected(1));
    watch_sleep(true);
    s.ble=BLE_READY;
    publish(&s);
    assert(!connected(1) && watch_asleep());
    watch_sleep(false);
    watch_show(CONTROL);
    shell_command(RADIO);
    wireless_take(&r);
    assert(!r.bluetooth && !enabled(1));
    s.ble=BLE_OFF;s.wifi=NET_AP;
    publish(&s);
    assert(enabled(0) && !connected(0));
    s.wifi=NET_FAILED;
    publish(&s);
    assert(!connected(0));
    shell_command(SET_WIFI);
    shell_command(SEARCH_WIFI);
    wireless_take(&r);
    assert(r.op==NET_MANUAL);
    s.wifi=NET_OFF;s.remembered=true;
    publish(&s);
    shell_command(FORGET_WIFI);
    wireless_take(&r);
    assert(r.op==NET_FORGET && !enabled(0));
    puts("PASS wireless LVGL (scan, select, mask, validate, cancel, submit, DHCP, stop, BLE, sleep, AP, retry)");
    return 0;
}


