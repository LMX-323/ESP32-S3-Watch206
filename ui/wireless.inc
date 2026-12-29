// Included from deck.inc. Radio state and input controls belong to LVGL.
#include "wireless.h"
LV_FONT_DECLARE(wrist_21)
enum { SEARCH_WIFI=140, JOIN_WIFI, FORGET_WIFI=143, LAN_TOGGLE=144, QUICK_ACCEPT=145, AP_FIRST=150 };
static wireless_state radios;
static wireless_request outgoing;
static char selected_ap[33];
static lv_obj_t *password_field,*password_hint;
static int radio_switch_from=-1;
#ifdef WATCH206_IOS
enum { FORGET_PHONE=142, STORE_BLE=9, LAN_LOCK=0x4c414e31, PAIR_LOCK=0x50414952 };
static bool confirm_phone,resume_ble;
static lv_obj_t *pair_box;
static void ble_startup(bool enabled){
    uint8_t v=enabled;
    if(resume_ble!=enabled && svc_write(STORE_BLE,&v,sizeof v))resume_ble=enabled;
}
void ios_attention(void){
    if(!opt.bt || opt.dnd || notice_locked() || alert_active())return;
    if(watch_asleep())watch_sleep(false);
}
static void pairing_display(unsigned pin){
    if(pair_box){
        lv_obj_delete(pair_box);pair_box=NULL;
        power_unlock(PAIR_LOCK);
    }
    if(!pin)return;
    if(!power_lock(PAIR_LOCK,45000))return;
    pair_box=box(lv_layer_top(),20,145,370,186,24,PANEL);
    lv_obj_add_flag(pair_box,LV_OBJ_FLAG_CLICKABLE);
    label(pair_box,0,26,370,&wrist_21,WHITE,"在 iPhone 上输入配对码");
    char code[12];snprintf(code,sizeof code,"%06u",pin-1);
    label(pair_box,0,76,370,&watch_34,MINT,code);
    label(pair_box,0,134,370,&wrist_21,GRAY,"仅在自己的手机上确认");
}
#endif

#ifdef WATCH206_MQTT
#include "mq_panel.inc"
#endif
void wireless_ui_init(void){
    // Legacy preferences were simulated switches, not permission to transmit.
    deck.wifi=opt.bt=false;
#ifdef WATCH206_IOS
    uint8_t v=0;
    resume_ble=opt.bt=svc_read(STORE_BLE,&v,sizeof v)==sizeof v && v==1;
#endif
    provided[0]=provided[1]=true;
    status_update(POWER);
}
static const char *radio_text(int i){
    static const char *const wifi[]={"已关闭","扫描中","未连接","连接中","已连接","B14 热点","连接失败","启动失败"};
    static const char *const ble[]={"已关闭","启动中","可连接","已连接","启动失败"};
    if(!i && (radios.wifi==NET_FAILED || radios.wifi==NET_ERROR))return wifi[radios.wifi];
    if(!enabled(i))return wifi[0];
#ifdef WATCH206_MUSIC
    if(!i && radios.wifi==NET_AP && transfer_active())return "Watch206-Flow";
#endif
    if(i){
#ifdef WATCH206_IOS
        if(radios.ble==BLE_LINK){
            static const char *const state[]={"已连接","等待配对","加密中","正在同步","等待授权","通知已同步","请重新配对"};
            return state[radios.ios];
        }
#endif
        return ble[radios.ble];
    }
    return names[0][0]?names[0]:wifi[radios.wifi];
}
void wireless_take(wireless_request *out){
    *out=outgoing;
#ifdef WATCH206_IOS
    out->quick_page=watch_current()==SETTINGS && section==SET_WIFI && !selected_ap[0] &&
                    !watch_asleep() && !pair_box && radios.wifi==NET_UP;
#endif
    out->battery=data.battery;
    out->bluetooth=opt.bt;
    memset(&outgoing,0,sizeof outgoing);
}
void wireless_publish(const wireless_state *s){
#ifdef WATCH206_MQTT
    // watch_show cannot remount a page under an alarm. Keep the reading
    // token protecting the detail widgets until the alert has gone away.
    if(mq_reading && !alert_active() && watch_current()==CODEX &&
       (notice_locked() || s->mq.prompt.token!=mq_reading)){
        mq_close();pop_detail();
    }
#endif
    if(!memcmp(&radios,s,sizeof radios) || outgoing.op!=NET_NONE)return;
    bool changed=radios.remembered!=s->remembered || radios.wifi!=s->wifi || radios.count!=s->count ||
                 strcmp(radios.ip,s->ip) || strcmp(radios.ssid,s->ssid) ||
                 memcmp(radios.aps,s->aps,sizeof s->aps);
    bool bt_changed=radios.ble!=s->ble || strcmp(radios.device,s->device);
#ifdef WATCH206_IOS
    if(s->quick_code && s->quick_code!=radios.quick_code && !watch_asleep())
        power_lock(LAN_LOCK,30000);
    if(!s->quick_code && s->lan_state!=1 && power_locked(LAN_LOCK))power_unlock(LAN_LOCK);
    changed|=radios.quick_code!=s->quick_code;
    changed|=radios.lan_state!=s->lan_state || strcmp(radios.lan_code,s->lan_code);
    bt_changed|=radios.ios!=s->ios || radios.bonded!=s->bonded;
    if(radios.pin!=s->pin)pairing_display(opt.bt?s->pin:0);
    if(!s->bonded)confirm_phone=false;
    if(opt.bt && s->bonded && s->ble==BLE_LINK)ble_startup(true);
#endif
#ifdef WATCH206_MQTT
    bool mode_changed=radios.mq.mode!=s->mq.mode;
    bool panel_changed=mode_changed || radios.mq.phase!=s->mq.phase || bt_changed ||
        (mq_details && memcmp(&radios.mq,&s->mq,sizeof s->mq));
    bool codex_changed=mode_changed || radios.mq.code!=s->mq.code || radios.mq.pct!=s->mq.pct ||
        radios.mq.prompt.token!=s->mq.prompt.token;
#endif
    radios=*s;
#ifdef WATCH206_MQTT
    mq_home_hint();
#endif
    deck.wifi=s->wifi!=NET_OFF && s->wifi!=NET_FAILED && s->wifi!=NET_ERROR;
    snprintf(names[0],sizeof names[0],"%s",s->wifi==NET_UP?s->ssid:"");
    snprintf(names[1],sizeof names[1],"%s",s->ble==BLE_LINK?"BLE":"");
    if(watch_asleep() || !live_status.bar)return;
    status_update(POWER);
    watch_page page=watch_current();
#ifdef WATCH206_MQTT
    if(page==CODEX && !data.demo){
        if(codex_changed && !mq_reading)mq_codex_update();
        return;
    }
    if(page==SETTINGS && section==MQ_OPEN){
        if(panel_changed && !mq_confirm)wireless_refresh_page();
        return;
    }
#endif
    if(page==CONTROL)deck_refresh(0);
    else if(page==SETTINGS && (!section ||
       (section==SET_WIFI && !selected_ap[0] && changed) || (section==SET_BT && bt_changed)))
        wireless_refresh_page();
}
static void wifi_command(int op){
    memset(&outgoing,0,sizeof outgoing);
    outgoing.op=op;
    names[0][0]=0;
    deck.wifi=op!=NET_STOP;
    radios.wifi=op==NET_STOP?NET_OFF:(op==NET_SEARCH || op==NET_MANUAL)?NET_SCAN:NET_JOIN;
    radios.count=0;
}
static void finish_input(lv_event_t *e){
    request(lv_event_get_code(e)==LV_EVENT_READY?JOIN_WIFI:BACK);
}
static void wifi_input(void){
    ui_line(root,32,91,346,&wrist_21,SKY,selected_ap,LV_TEXT_ALIGN_CENTER);
    password_field=lv_textarea_create(root);
    lv_obj_set_pos(password_field,22,128);lv_obj_set_size(password_field,366,58);
    lv_textarea_set_one_line(password_field,true);
    lv_textarea_set_password_mode(password_field,true);
    lv_textarea_set_max_length(password_field,63);
    lv_textarea_set_placeholder_text(password_field,"Wi-Fi password");
    password_hint=label(root,0,197,W,&wrist_21,GRAY,"输入密码后点右下角确认");
    lv_obj_t *kb=lv_keyboard_create(root);
    lv_obj_set_size(kb,404,224);lv_obj_align(kb,LV_ALIGN_BOTTOM_MID,0,-36);
    lv_keyboard_set_textarea(kb,password_field);
    lv_obj_add_event_cb(kb,finish_input,LV_EVENT_READY,NULL);
    lv_obj_add_event_cb(kb,finish_input,LV_EVENT_CANCEL,NULL);
}
static bool wireless_action(int action){
#ifdef WATCH206_MQTT
    if(mq_action(action))return true;
#endif
#ifdef WATCH206_IOS
    if(action==FORGET_PHONE && section==SET_BT && opt.bt && radios.bonded){
        if(confirm_phone){
            outgoing.forget=true;
            notices_connect(false);
            ble_startup(false);
        }
        confirm_phone=!confirm_phone;
        watch_show(SETTINGS);
        return true;
    }
    confirm_phone=false;
#endif
    if(action==RADIO){
        opt.bt=!opt.bt;
#ifdef WATCH206_IOS
        if(!opt.bt){
            ble_startup(false);notices_connect(false);
            pairing_display(0);
        }
#endif
        names[1][0]=0;
        radios.ble=opt.bt?BLE_BOOT:BLE_OFF;
    }else if(action==WIFI)wifi_command(deck.wifi?NET_STOP:NET_SEARCH);
    else if(watch_current()!=SETTINGS || section!=SET_WIFI)return false;
#ifdef WATCH206_IOS
    else if(action==QUICK_ACCEPT && radios.quick_code && radios.wifi==NET_UP){
        outgoing.quick_confirm=radios.quick_code;
    }
    else if(action==LAN_TOGGLE && radios.wifi==NET_UP){
        if(radios.lan_state<=0)power_lock(LAN_LOCK,60000);
        outgoing.lan_toggle=true;
    }
#endif
    else if(action==SEARCH_WIFI)wifi_command(NET_MANUAL);
    else if(action==FORGET_WIFI && radios.wifi==NET_OFF)outgoing.op=NET_FORGET;
    else if(action>=AP_FIRST && action<AP_FIRST+radios.count){
        memcpy(selected_ap,radios.aps[action-AP_FIRST].ssid,sizeof selected_ap);
    }else if(action==JOIN_WIFI && password_field && selected_ap[0]){
        const char *pass=lv_textarea_get_text(password_field);
        if(strlen(pass)<8 || strlen(pass)>63){
            lv_label_set_text(password_hint,"密码需要 8 到 63 字节");
            lv_obj_set_style_text_color(password_hint,C(CORAL),0);
            return true;
        }
        wifi_command(NET_CONNECT);
        memcpy(outgoing.ssid,selected_ap,sizeof selected_ap);
        memcpy(outgoing.password,pass,strlen(pass)+1);
        selected_ap[0]=0;
    }else return false;
    if(!deck_refresh(action)){
        // A radio detail page replaces its scan/pair controls. Preserve the
        // moving switch through that synchronous rebuild.
        if(watch_current()==SETTINGS && ((action==RADIO && section==SET_BT) ||
           (action==WIFI && section==SET_WIFI && !selected_ap[0])))
            radio_switch_from=(int)(intptr_t)lv_obj_get_user_data(switches[0]);
        watch_show(watch_current());
        radio_switch_from=-1;
    }
    return true;
}
static void wireless_details(int i){
    if(!i && selected_ap[0]){wifi_input();return;}
    bool on=enabled(i);
    lv_obj_t *row=ui_surface(root,20,89,370,64,18,PANEL,i?RADIO:WIFI,false);
    ui_line(row,18,18,263,&wrist_21,WHITE,radio_text(i),LV_TEXT_ALIGN_LEFT);
    switches[0]=make_switch(row,18,on);
    if(radio_switch_from>=0){
        lv_obj_set_user_data(switches[0],(void*)(intptr_t)radio_switch_from);
        switch_to(switches[0],on);
    }
    if(i){
        glyph(root,187,198,RADIO,on?SKY:GRAY);
        label(root,0,258,W,&wrist_21,WHITE,on?radios.device:"Watch206");
#ifdef WATCH206_IOS
        label(root,0,302,W,&wrist_21,GRAY,!on?"开启后连接 iPhone":
              radios.ios==IOS_SYNC?"通知中心可查看消息":
              radios.bonded?"在 iPhone 允许共享系统通知":"在 iPhone 蓝牙设置中配对");
        label(root,0,337,W,&wrist_21,GRAY,on && radios.ios==IOS_SYNC?"息屏时保持连接":"首次连接请允许通知");
        if(on && radios.bonded){
            lv_obj_t *row2=ui_surface(root,62,389,286,55,18,PANEL,FORGET_PHONE,false);
            label(row2,0,14,286,&wrist_21,CORAL,confirm_phone?"再点一次确认解除":"解除配对");
        }
#else
        label(root,0,303,W,&wrist_21,GRAY,on?"手机用 BLE 应用连接":"开启后可用手机连接");
        label(root,0,337,W,&wrist_21,GRAY,"支持读取和订阅手表电量");
#endif
    }else if(!on && radios.wifi==NET_OFF){
        label(root,0,213,W,&wrist_21,GRAY,radios.remembered?"开启后自动连接上次的网络":"开启后扫描附近的 2.4 GHz 网络");
        if(radios.remembered){
            lv_obj_t *forget=ui_surface(root,62,298,286,55,18,PANEL,FORGET_WIFI,false);
            label(forget,0,14,286,&wrist_21,CORAL,"清除 Wi-Fi 密码");
        }
    }else if(radios.wifi==NET_UP || radios.wifi==NET_AP || radios.wifi==NET_JOIN){
        label(root,0,radios.wifi==NET_UP?174:211,W,&wrist_21,SKY,radios.wifi==NET_UP?radios.ip:
#ifdef WATCH206_MUSIC
              radios.wifi==NET_AP && transfer_active()?"Watch206-Flow":
#endif
              radios.wifi==NET_AP?"Watch206-B14":"正在获取网络地址");
        if(radios.wifi==NET_UP){
#ifdef WATCH206_IOS
            bool active=radios.lan_state>0;
            lv_obj_t *toggle=ui_surface(root,36,220,338,57,18,PANEL,LAN_TOGGLE,false);
            label(toggle,0,14,338,&wrist_21,active?CORAL:SKY,
                  active?"LAN  /  关闭":radios.lan_state<0?"LAN  /  ERROR":"LAN  /  开启");
            if(radios.quick_code){
                char code[32];snprintf(code,sizeof code,"PC   %04u   %04u",radios.quick_code/10000,radios.quick_code%10000);
                lv_obj_t *ok=ui_surface(root,36,292,338,60,18,UI_TRACK,QUICK_ACCEPT,false);
                label(ok,0,15,338,&wrist_21,MINT,code);
            }else if(radios.lan_state==3){
                label(root,0,304,W,&wrist_21,SKY,"PC  /  ...");
            }else if(radios.lan_state==1){
                for(int i=0;i<2;i++){
                    char line[28];
                    const char *k=radios.lan_code+16*i;
                    snprintf(line,sizeof line,"%.4s %.4s %.4s %.4s",k,k+4,k+8,k+12);
                    label(root,0,289+i*32,W,&wrist_21,WHITE,line);
                }
            }else if(radios.lan_state==2)label(root,0,304,W,&wrist_21,SKY,"LAN  /  已连接");
            lv_obj_t *scan=ui_surface(root,62,376,286,55,18,PANEL,SEARCH_WIFI,false);
#else
            lv_obj_t *scan=ui_surface(root,62,298,286,55,18,PANEL,SEARCH_WIFI,false);
#endif
            label(scan,0,14,286,&wrist_21,SKY,"重新扫描");
        }
    }else if(radios.wifi==NET_SCAN){
        label(root,0,213,W,&wrist_21,GRAY,"正在扫描 2.4 GHz 网络");
    }else{
        lv_obj_t *scan=ui_surface(root,20,166,370,53,16,UI_TRACK,SEARCH_WIFI,false);
        label(scan,0,12,370,&wrist_21,SKY,"重新扫描");
        if(!radios.count){
            label(root,0,260,W,&wrist_21,GRAY,radios.wifi==NET_FAILED?"请检查密码和信号后重新扫描":"未找到可用的 WPA2 网络");
            return;
        }
        lv_obj_t *list=box(root,20,232,370,228,16,0);
        lv_obj_add_flag(list,LV_OBJ_FLAG_SCROLLABLE|LV_OBJ_FLAG_EVENT_BUBBLE);
        lv_obj_set_scroll_dir(list,LV_DIR_VER);
        for(int n=0;n<radios.count;n++){
            lv_obj_t *ap=ui_surface(list,0,n*60,370,55,16,PANEL,AP_FIRST+n,false);
            ui_line(ap,16,14,246,&wrist_21,WHITE,radios.aps[n].ssid,LV_TEXT_ALIGN_LEFT);
            char signal[16];snprintf(signal,sizeof signal,"%d dBm",radios.aps[n].rssi);
            ui_line(ap,266,15,89,&wrist_21,GRAY,signal,LV_TEXT_ALIGN_RIGHT);
        }
    }
}
