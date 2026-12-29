// All Wi-Fi operations, including USB provisioning and the B14 AP, run
// in lab_loop. Never wait for a scan, DHCP or BLE sync under the UI lock.
static wireless_state links;
static bool standalone,events_installed;
static atomic_int scan_done;
static atomic_bool disconnected,has_ip;
static uint64_t scan_deadline,join_deadline,retry_at;
static unsigned retries;
enum { STORE_WIFI=10 };
typedef struct { char ssid[33],password[64]; } wifi_profile;
static wifi_profile pending_wifi;
static bool auto_join,profile_checked;

static bool read_wifi(wifi_profile *p){
    return load(STORE_WIFI,p,sizeof *p)==sizeof *p && p->ssid[0] &&
           !p->ssid[32] && !p->password[63] && strlen(p->password)>=8;
}

static void wifi_event(void *arg,esp_event_base_t base,int32_t id,void *data){
    if(id==WIFI_EVENT_SCAN_DONE){
        const wifi_event_sta_scan_done_t *event=data;
        atomic_store(&scan_done,event->status?-1:1);
    }
    if(id==WIFI_EVENT_STA_DISCONNECTED){
        atomic_store(&has_ip,false);
        atomic_store(&disconnected,true);
    }
}
static void station_ip(void *arg,esp_event_base_t base,int32_t id,void *data){
    if(id==IP_EVENT_STA_GOT_IP && ((ip_event_got_ip_t *)data)->esp_netif==wrist_net)
        atomic_store(&has_ip,true);
    if(id==IP_EVENT_STA_LOST_IP)atomic_store(&has_ip,false);
}
static bool wireless_net(void){
    if(!wrist_net){
        esp_err_t err=esp_netif_init();
        if(err!=ESP_OK && err!=ESP_ERR_INVALID_STATE)return false;
        err=esp_event_loop_create_default();
        if(err!=ESP_OK && err!=ESP_ERR_INVALID_STATE)return false;
        wrist_net=esp_netif_create_default_wifi_sta();
        if(!wrist_net)return false;
    }
    if(!events_installed){
        if(esp_event_handler_register(WIFI_EVENT,ESP_EVENT_ANY_ID,wifi_event,NULL)!=ESP_OK)return false;
        events_installed=esp_event_handler_register(IP_EVENT,ESP_EVENT_ANY_ID,station_ip,NULL)==ESP_OK;
        if(!events_installed)esp_event_handler_unregister(WIFI_EVENT,ESP_EVENT_ANY_ID,wifi_event);
    }
    return events_installed;
}
static void wireless_stop(net_phase next){
    mbedtls_platform_zeroize(&pending_wifi,sizeof pending_wifi);
    if(standalone){
        if(links.wifi==NET_SCAN)esp_wifi_scan_stop();
        esp_wifi_clear_ap_list();
        weather_session(false);
        esp_wifi_stop();
        esp_wifi_deinit();
        standalone=false;
    }
    if(atomic_load(&wrist_active))wrist_stop();
    if(wifi_init)radio_off();
    atomic_store(&has_ip,false);
    links.wifi=next;
    links.ip[0]=links.ssid[0]=0;
    links.count=0;
    memset(links.aps,0,sizeof links.aps);
    join_deadline=retry_at=scan_deadline=retries=0;
}
static bool wireless_search(void){
    if(!wireless_net())return false;
    wifi_init_config_t cfg=WIFI_INIT_CONFIG_DEFAULT();
    cfg.nvs_enable=false;
    if(esp_wifi_init(&cfg)!=ESP_OK)return false;
    standalone=true;
    atomic_store(&scan_done,0);
    if(esp_wifi_set_storage(WIFI_STORAGE_RAM)!=ESP_OK ||
       esp_wifi_set_mode(WIFI_MODE_STA)!=ESP_OK || esp_wifi_start()!=ESP_OK ||
       esp_wifi_scan_start(NULL,false)!=ESP_OK)return false;
    links.wifi=NET_SCAN;
    scan_deadline=mono_ms()+12000;
    return true;
}
// SSIDs are bytes. Only hand complete, printable UTF-8 strings to LVGL.
static bool display_ssid(const uint8_t *p){
    if(!*p)return false;
    while(*p){
        unsigned c=*p++;
        if(c<32 || c==127)return false;
        if(c<128)continue;
        if(c<0xc2 || c>0xf4)return false;
        if((c==0xe0 && *p<0xa0) || (c==0xed && *p>=0xa0) ||
           (c==0xf0 && *p<0x90) || (c==0xf4 && *p>=0x90))return false;
        for(int n=c<0xe0?1:c<0xf0?2:3;n;n--)
            if((*p++&0xc0)!=0x80)return false;
    }
    return true;
}
static void wireless_results(void){
    wifi_ap_record_t ap;
    uint16_t count=0;
    if(esp_wifi_scan_get_ap_num(&count)!=ESP_OK){
        wireless_stop(NET_ERROR);
        return;
    }
    for(unsigned n=0;n<count && links.count<NETWORK_LIMIT;n++){
        if(esp_wifi_scan_get_ap_record(&ap)!=ESP_OK)break;
        if(ap.authmode!=WIFI_AUTH_WPA2_PSK && ap.authmode!=WIFI_AUTH_WPA_WPA2_PSK &&
           ap.authmode!=WIFI_AUTH_WPA2_WPA3_PSK)continue;
        ap.ssid[32]=0;
        if(!display_ssid(ap.ssid))continue;
        bool duplicate=false;
        for(int i=0;i<links.count;i++)
            if(!strcmp(links.aps[i].ssid,(char *)ap.ssid))duplicate=true;
        if(duplicate)continue;
        watch_ap *item=&links.aps[links.count++];
        memcpy(item->ssid,ap.ssid,strlen((char *)ap.ssid)+1);
        item->rssi=ap.rssi;
    }
    esp_wifi_clear_ap_list();
    links.wifi=NET_LIST;
}
static void wireless_connecting(void){
    links.wifi=NET_JOIN;
    links.count=0;
    links.ip[0]=0;
    retry_at=retries=0;
    join_deadline=mono_ms()+30000;
}
static bool wireless_connect(const wireless_request *r){
    if(!standalone || links.wifi!=NET_LIST || !r->ssid[0] || strlen(r->password)<8)return false;
    wifi_config_t cfg={0};
    memcpy(cfg.sta.ssid,r->ssid,strlen(r->ssid));
    memcpy(cfg.sta.password,r->password,strlen(r->password));
    cfg.sta.threshold.authmode=WIFI_AUTH_WPA2_PSK;
    cfg.sta.scan_method=WIFI_ALL_CHANNEL_SCAN;
    atomic_store(&has_ip,false);
    atomic_store(&disconnected,false);
    esp_err_t result=esp_wifi_set_config(WIFI_IF_STA,&cfg);
    mbedtls_platform_zeroize(&cfg,sizeof cfg);
    if(result!=ESP_OK || esp_wifi_connect()!=ESP_OK)return false;
    if(!auto_join){
        strcpy(pending_wifi.ssid,r->ssid);
        strcpy(pending_wifi.password,r->password);
    }
    wireless_connecting();
    return true;
}
static void wireless_station(void){
    uint64_t now=mono_ms();
    bool lost=atomic_exchange(&disconnected,false);
    wifi_ap_record_t ap;
    esp_netif_ip_info_t info;
    if(atomic_load(&has_ip) && esp_wifi_sta_get_ap_info(&ap)==ESP_OK &&
       esp_netif_get_ip_info(wrist_net,&info)==ESP_OK && info.ip.addr){
        if(links.wifi!=NET_UP && standalone){
            if(pending_wifi.ssid[0]){
                if(!strncmp(pending_wifi.ssid,(char *)ap.ssid,32) &&
                   save(STORE_WIFI,&pending_wifi,sizeof pending_wifi))links.remembered=true;
                mbedtls_platform_zeroize(&pending_wifi,sizeof pending_wifi);
            }
            weather_session(true);
        }
        links.wifi=NET_UP;
        snprintf(links.ip,sizeof links.ip,IPSTR,IP2STR(&info.ip));
        ap.ssid[32]=0;
        snprintf(links.ssid,sizeof links.ssid,"%s",display_ssid(ap.ssid)?(char *)ap.ssid:"Wi-Fi");
        return;
    }
    if(links.wifi==NET_UP){
        wireless_connecting();
        lost=true;
    }
    if(now>=join_deadline || (lost && retries>=3)){
        wireless_stop(NET_FAILED);
        return;
    }
    if(lost && !retry_at)retry_at=now+(1000U<<retries);
    if(retry_at && now>=retry_at){
        retry_at=0;
        retries++;
        if(esp_wifi_connect()!=ESP_OK)atomic_store(&disconnected,true);
    }
}
#ifdef WATCH206_IOS
static void lan_poll(bool toggle);
static void quick_poll(const wireless_request *r);
#endif
#ifdef WATCH206_MUSIC
#include "../../transfer/radio.inc"
#endif
static void wireless_poll(void){
    wireless_request r;
    if(!lvgl_port_lock(20))return;
    wireless_take(&r);
    lvgl_port_unlock();

    if(!profile_checked){
        wifi_profile p={0};
        links.remembered=read_wifi(&p);
        mbedtls_platform_zeroize(&p,sizeof p);
        profile_checked=true;
    }
#ifdef WATCH206_MUSIC
    wf_poll(&r);
    if(transfer_active()){r.quick_page=false;r.quick_confirm=0;}
#endif
    if(r.op==NET_FORGET && links.wifi==NET_OFF){
        wifi_profile empty={0};
        if(save(STORE_WIFI,&empty,sizeof empty))links.remembered=false;
    }
    if(r.op==NET_STOP)wireless_stop(NET_OFF);
    else if((r.op==NET_SEARCH || r.op==NET_MANUAL) && !wifi_init && !atomic_load(&wrist_active)){
        wireless_stop(NET_OFF);
        auto_join=r.op==NET_SEARCH;
        if(!wireless_search())wireless_stop(NET_ERROR);
    }else if(r.op==NET_CONNECT && standalone && !wireless_connect(&r))wireless_stop(NET_FAILED);
    mbedtls_platform_zeroize(r.password,sizeof r.password);
#ifdef WATCH206_MUSIC
    if(wf_ap_driver)links.wifi=NET_AP;
    else
#endif
    if(wifi_init)links.wifi=NET_AP;
    else if(links.wifi==NET_AP)links.wifi=NET_OFF;
    if(links.wifi==NET_SCAN){
        int done=atomic_load(&scan_done);
        if(done>0){
            wireless_results();
            wifi_profile p={0};
            if(auto_join && links.remembered && read_wifi(&p)){
                for(int i=0;i<links.count;i++){
                    if(strcmp(links.aps[i].ssid,p.ssid))continue;
                    strcpy(r.ssid,p.ssid);
                    strcpy(r.password,p.password);
                    if(!wireless_connect(&r))wireless_stop(NET_FAILED);
                    mbedtls_platform_zeroize(r.password,sizeof r.password);
                    break;
                }
            }
            auto_join=false;
            mbedtls_platform_zeroize(&p,sizeof p);
        }
        else if(done<0 || mono_ms()>=scan_deadline)wireless_stop(NET_ERROR);
    }
    if(links.wifi==NET_JOIN || links.wifi==NET_UP){
        if(standalone || atomic_load(&wrist_active))wireless_station();
        else wireless_stop(NET_OFF);
    }
#ifdef WATCH206_IOS
    lan_poll(r.lan_toggle);
    quick_poll(&r);
#ifdef WATCH206_MQTT
    mq_poll(&r,&links,standalone);
#endif
    if(r.forget)atomic_store(&ios_forget,true);
    if(!phone_broken)
#else
    if(!r.bluetooth || links.ble!=BLE_FAILED)
#endif
        links.ble=phone_poll(r.bluetooth,r.battery,links.device);
    if(lvgl_port_lock(20)){
#ifdef WATCH206_IOS
        ios_present(r.bluetooth,&links);
#ifdef WATCH206_MQTT
        mq_present(&links);
#endif
#endif
        wireless_publish(&links);
        lvgl_port_unlock();
    }
}
