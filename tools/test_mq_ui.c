#include <assert.h>
#include "shell.c"
void ios_dismiss(uint32_t token){}
static uint16_t screen[H][W],pixels[W*40];
static unsigned long long drawn;
static void flush(lv_display_t *d,const lv_area_t *a,uint8_t *buf){
    int n=a->x2-a->x1+1;
    for(int y=a->y1;y<=a->y2;y++){memcpy(&screen[y][a->x1],buf,2*n);buf+=2*n;drawn+=n;}
    lv_display_flush_ready(d);
}
static void pump(void){for(int i=0;i<7;i++){lv_tick_inc(25);lv_timer_handler();}}
static void snap(const char *name){
    pump();
    FILE *f=fopen(name,"wb");assert(f);assert(fwrite(screen,1,sizeof screen,f)==sizeof screen);fclose(f);
}
static void click(int action){system_input();request(action);pump();}
static lv_obj_t *find_label(lv_obj_t *p,const char *str){
    if(lv_obj_check_type(p,&lv_label_class) && !strcmp(lv_label_get_text(p),str))return p;
    for(int i=0;i<lv_obj_get_child_count(p);i++){
        lv_obj_t *l=find_label(lv_obj_get_child(p,i),str);
        if(l)return l;
    }
    return NULL;
}
static lv_indev_t *finger;
static lv_point_t point;
static bool pressed;
static void read_finger(lv_indev_t *device,lv_indev_data_t *event){
    event->point=point;
    event->state=pressed?LV_INDEV_STATE_PRESSED:LV_INDEV_STATE_RELEASED;
}
static void touch(int x,int y,bool down){
    point=(lv_point_t){x,y};pressed=down;
    lv_tick_inc(20);lv_indev_read(finger);lv_timer_handler();
}
static void swipe_back(void){
    pump();pump();
    touch(5,242,true);touch(66,242,true);touch(189,242,true);touch(194,242,false);
    pump();pump();
}
static void tap_text(const char *str){
    pump();pump();
    lv_obj_t *l=find_label(root,str);if(!l)fprintf(stderr,"missing %s on %d\n",str,watch_current());assert(l);
    lv_obj_t *b=lv_obj_get_parent(l);
    assert(lv_obj_has_flag(b,LV_OBJ_FLAG_CLICKABLE));
    lv_area_t a;lv_obj_get_coords(b,&a);
    int x=(a.x1+a.x2)/2,y=(a.y1+a.y2)/2;
    touch(x,y,true);touch(x,y,false);pump();pump();
}
static void post(wireless_state *s){
    mq_codex(s->mq.code,s->mq.pct);wireless_publish(s);pump();pump();
}
int main(void){
    lv_init();
    lv_display_t *d=lv_display_create(W,H);
    lv_display_set_buffers(d,pixels,NULL,sizeof pixels,LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(d,flush);
    finger=lv_indev_create();lv_indev_set_type(finger,LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(finger,read_finger);
    watch_data model={.month=12,.day=27,.hour=10,.minute=28,.battery=75,.quota=-1};
    watch_init(&model);wireless_ui_init();
    wireless_request r;
    wireless_state s={.ble=BLE_LINK,.ios=IOS_SYNC,.bonded=true,.device="Watch206-ABCD",
                      .mq={.code=-1,.pct=-1}};
    watch_show(CONTROL);click(RADIO);click(SET_BT);
    post(&s);assert(section==SET_BT && connected(1));
    watch_show(HOME);click(LAUNCHER);tap_text("Codex");
    assert(watch_current()==CODEX && !find_label(root,"下一项"));
    snap("local/mq-off.raw");
    tap_text("数据同步");assert(section==MQ_OPEN && watch_current()==SETTINGS);
    tap_text("Wi-Fi 直连");assert(section==SET_WIFI);click(BACK);assert(section==MQ_OPEN);
    tap_text("通过 iPhone 中转");wireless_take(&r);
    assert(r.mq.change && r.mq.mode==MQ_BLE && r.bluetooth);
    s.mq=(mq_view){.mode=MQ_BLE,.phase=MQ_SUB,.received=3,.sent=1,.code=1,.pct=68,.mtu=185};
    post(&s);snap("local/mq-panel.raw");
    tap_text("连接详情  >");assert(mq_details);snap("local/mq-details.raw");swipe_back();assert(!mq_details);
    tap_text("让手机重新搜索手表");wireless_take(&r);assert(!r.mq.scan && mq_confirm);
    snap("local/mq-confirm.raw");tap_text("取消");assert(!mq_confirm);
    tap_text("让手机重新搜索手表");tap_text("断开并重新搜索");wireless_take(&r);assert(r.mq.scan);
    tap_text("通过 iPhone 中转");wireless_take(&r);assert(!r.mq.change);
    swipe_back();assert(watch_current()==CODEX);
    assert(bridge_state()==BR_RUNNING && data.quota==68);
    model.second=1;watch_update(&model);assert(data.quota==68 && find_label(root,"68%"));
    click(BACK);assert(watch_current()==LAUNCHER);
    touch(204,373,true);touch(204,295,true);touch(204,194,true);touch(204,187,false);pump();pump();
    tap_text("无线传输");assert(watch_current()==TRANSFER);
    tap_text("局域网");assert(transfer_active() && find_label(root,"结束传输"));
    tap_text("结束传输");assert(!transfer_active());
    tap_text("手表热点");assert(transfer_active() && find_label(root,"手表热点  Watch206-Flow"));
    watch_sleep(true);pump();watch_sleep(false);pump();
    assert(transfer_active());click(LAUNCHER);
    if(!grid_y){touch(204,373,true);touch(204,220,true);touch(204,188,false);pump();pump();}
    assert(watch_current()==LAUNCHER && grid_y>0);
    tap_text("无线传输");assert(watch_current()==TRANSFER);
    tap_text("结束传输");assert(!transfer_active());
    swipe_back();assert(watch_current()==LAUNCHER);
    printf("PASS transfer launcher, LAN, hotspot, sleep and exit\n");
    tap_text("设置");snap("local/mq-settings.raw");
    tap_text("数据同步");assert(section==MQ_OPEN);
    tap_text("关闭同步");wireless_take(&r);assert(r.mq.change && r.mq.mode==MQ_OFF);
    s.wifi=NET_UP;post(&s);tap_text("Wi-Fi 直连");wireless_take(&r);assert(r.mq.change && r.mq.mode==MQ_WIFI);
    click(BACK);assert(!section && watch_current()==SETTINGS);
    click(BACK);assert(watch_current()==LAUNCHER);
    touch(204,140,true);touch(204,225,true);touch(204,324,true);touch(204,335,false);pump();pump();
    s.wifi=NET_OFF;
    s.mq.prompt=(mq_prompt){.kind=MQ_CHOICE,.token=11,.count=2,
        .message="固件编译完成。先看哪一项？",.buttons={"测试结果","代码改动"}};
    post(&s);tap_text("Codex");snap("local/mq-codex.raw");
    tap_text("有消息待回复");assert(mq_reading==11 && watch_current()==CODEX);
    snap("local/mq-choice.raw");
    swipe_back();assert(!mq_reading && watch_current()==CODEX);tap_text("有消息待回复");
    tap_text("代码改动");wireless_take(&r);assert(r.mq.index==1 && r.mq.token==11 && !mq_reading);
    s.mq.prompt=(mq_prompt){.kind=MQ_TEXT,.token=12,.message="下一步做什么？"};
    post(&s);
    notice_lock(true);click(MQ_READ);assert(!mq_reading);notice_lock(false);
    tap_text("有消息待回复");assert(mq_edit);snap("local/mq-edit.raw");
    lv_textarea_set_text(mq_edit,"yes");
    s.mq.received++;s.mq.pct=52;post(&s);assert(!strcmp(lv_textarea_get_text(mq_edit),"yes"));
    lv_obj_send_event(lv_obj_get_child(root,lv_obj_get_index(mq_edit)+1),LV_EVENT_READY,NULL);pump();
    wireless_take(&r);assert(r.mq.token==12 && !strcmp(r.mq.text,"yes"));
    click(MQ_READ);assert(mq_edit);
    alert_show(false);assert(alert_active());
    s.mq.prompt=(mq_prompt){0};post(&s);
    assert(mq_reading);
    alert_action(ALERT_END);pump();pump();pump();pump();pump();
    post(&s);
    assert(!mq_reading && !mq_edit && watch_current()==CODEX);
    click(MQ_REPLY_TEXT);wireless_take(&r);assert(!r.mq.token);
    s.mq.prompt=(mq_prompt){.kind=MQ_SLEEP,.token=14,.message="Sleep display?"};
    post(&s);click(MQ_READ);click(MQ_CONFIRM);wireless_take(&r);
    assert(!r.mq.token && mq_confirm);
    click(MQ_CONFIRM);wireless_take(&r);assert(r.mq.token==14);
    s.mq.code=-1;s.mq.pct=-1;s.mq.prompt=(mq_prompt){0};post(&s);
    assert(data.quota==-1 && find_label(root,"暂无数据"));
    s.mq.code=5;post(&s);assert(find_label(root,"空闲"));
    s.mq.code=2;post(&s);assert(find_label(root,"等待用户"));
    s.mq.code=4;post(&s);assert(find_label(root,"已完成"));
    for(int i=0;i<280;i++){click(MQ_OPEN);click(BACK);assert(watch_current()==CODEX && !section);}
    assert(lv_mem_test()==LV_RESULT_OK);
    watch_sleep(true);s.mq.received++;post(&s);assert(watch_asleep() && !mq_reading);
    watch_sleep(false);assert(watch_current()==HOME);
    s.mq.prompt=(mq_prompt){.kind=MQ_TEXT,.token=22,.message="Note"};
    post(&s);assert(mq_hint);
    tap_text("Codex  有新消息");assert(watch_current()==CODEX && mq_reading==22 && mq_edit && !mq_hint);
    notice_lock(true);assert(!mq_edit && !mq_reading);notice_lock(false);
    click(BACK);assert(watch_current()==HOME);
    post(&s);
    watch_show(LAUNCHER);tap_text("Codex");
    s.mq.prompt=(mq_prompt){.kind=MQ_CHOICE,.token=42,.count=4,.message="选择一项",.buttons={"A","B","C","D"}};
    post(&s);tap_text("有消息待回复");tap_text("D");wireless_take(&r);assert(r.mq.token==42 && r.mq.index==3);
    s.mq.prompt=(mq_prompt){.kind=MQ_NOTIFY,.token=43,.message="通知"};post(&s);
    tap_text("查看新消息");tap_text("已读");wireless_take(&r);assert(r.mq.token==43 && !r.mq.index);
    s.mq.prompt=(mq_prompt){.kind=MQ_CHOICE,.token=44,.count=1,.message="选择",.buttons={"A"}};
    post(&s);tap_text("有消息待回复");tap_text("拒绝回答");wireless_take(&r);assert(r.mq.token==44 && r.mq.index==-1);
    assert(lv_mem_test()==LV_RESULT_OK);
    printf("PASS LVGL pointer taps, edge swipes, Codex, alert expiry, home shortcut, data sync, settings, details, Wi-Fi, BLE, confirmation, quota ticks, choice, keyboard, lock, expiry, sleep, back, 560 transitions, heap, %llu pixels\n",drawn);
}
