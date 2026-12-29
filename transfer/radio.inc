// Included by wireless.inc, serialized with B16 radio commands in lab_loop.
#include "transfer.h"
#include "music.h"
#include "bsp/esp-bsp.h"
#include "esp_pm.h"
static wf_state wf;
static portMUX_TYPE wf_mux=portMUX_INITIALIZER_UNLOCKED;
static wf_state wf_view;
static atomic_int wf_cmd;
static atomic_bool wf_busy;
static bool wf_ap_driver,wf_card,wf_own_sta,wf_tuned;
static wifi_ps_type_t wf_old_ps;
static esp_pm_lock_handle_t wf_pm;
static uint32_t wf_addr,wf_mask;
static uint64_t wf_deadline;
bool transfer_active(void){return atomic_load(&wf_busy);}
wf_state wf_status(void){
    portENTER_CRITICAL(&wf_mux);
    wf_state s=wf_view;
    portEXIT_CRITICAL(&wf_mux);
    return s;
}
static void wf_publish(void){
    portENTER_CRITICAL(&wf_mux);
    wf_view=wf;
    portEXIT_CRITICAL(&wf_mux);
}
// Called only on the LVGL thread, same producer as MUSIC_ENTER.
void wf_request_mode(int op){
    if(op==WF_STOP){
        if(transfer_active())atomic_store(&wf_cmd,op);
        return;
    }
    if(atomic_exchange(&wf_busy,true))return;
    atomic_store(&wf_cmd,op);
}
static void wf_close(wf_phase why){
    wf=(wf_state){.phase=WF_END};wf_publish();
    // Retry shutdown before touching the card if the HTTP control mailbox failed.
    if(!wf_shutdown()){atomic_store(&wf_cmd,WF_STOP);return;}
    if(wf_card){bsp_sdcard_unmount();wf_card=false;}
    if(wf_tuned){esp_wifi_set_ps(wf_old_ps);wf_tuned=false;}
    if(wf_ap_driver){
        esp_wifi_stop();esp_wifi_deinit();wf_ap_driver=false;
        links.wifi=NET_OFF;links.ip[0]=0;
    }
    if(wf_own_sta){wireless_stop(NET_OFF);wf_own_sta=false;}
    if(wf_pm){esp_pm_lock_release(wf_pm);esp_pm_lock_delete(wf_pm);wf_pm=NULL;}
    wf=(wf_state){.phase=why};wf_publish();
    atomic_store(&wf_busy,false);
}
static bool wf_hotspot(void){
    if(!wireless_net())return false;
    if(!net)net=esp_netif_create_default_wifi_ap();
    if(!net)return false;
    wifi_init_config_t init=WIFI_INIT_CONFIG_DEFAULT();
    init.nvs_enable=false;
    if(esp_wifi_init(&init)!=ESP_OK)return false;
    wf_ap_driver=true;
    // ESP32 radio RNG is active after startup. Use a fresh key, never a stored AP profile.
    if(esp_wifi_set_storage(WIFI_STORAGE_RAM)!=ESP_OK || esp_wifi_set_mode(WIFI_MODE_STA)!=ESP_OK ||
       esp_wifi_start()!=ESP_OK)return false;
    snprintf(wf.password,sizeof wf.password,"%08lX%04X",(unsigned long)esp_random(),(unsigned)(esp_random()&65535));
    if(esp_wifi_stop()!=ESP_OK || esp_wifi_set_mode(WIFI_MODE_AP)!=ESP_OK)return false;
    wifi_config_t cfg={.ap={.ssid="Watch206-Flow",.channel=6,.authmode=WIFI_AUTH_WPA2_PSK,.max_connection=1}};
    strcpy((char*)cfg.ap.password,wf.password);
    if(esp_wifi_set_config(WIFI_IF_AP,&cfg)!=ESP_OK || esp_wifi_start()!=ESP_OK)return false;
    links.wifi=NET_AP;
    return true;
}
static void wf_poll(wireless_request *r){
    int cmd=atomic_exchange(&wf_cmd,0);
    if(cmd==WF_STOP){wf_close(WF_OFF);return;}
    if(cmd==WF_AP || cmd==WF_LAN){
        wf=(wf_state){.ap=cmd==WF_AP,.phase=WF_START};
        if(wifi_init || listener>=0 || atomic_load(&wrist_active) || lan_active ||
           (wf.ap && standalone) || r->op!=NET_NONE || r->lan_toggle){
            wf_close(WF_BUSY);return;
        }
        if(!wf.ap && links.wifi!=NET_UP){
            if(!standalone && links.remembered){
                auto_join=true;wf_own_sta=true;
                if(!wireless_search()){wf_close(WF_NEED_WIFI);return;}
            }else if(links.wifi!=NET_JOIN){wf_close(WF_NEED_WIFI);return;}
        }
        wf_deadline=mono_ms()+40000;
        wf_publish();
    }
    if(wf.phase!=WF_START && wf.phase!=WF_ON)return;
    if(r->op!=NET_NONE){wf_close(WF_OFF);return;}
    r->lan_toggle=false;
    if(wf.phase==WF_START && mono_ms()>=wf_deadline){wf_close(WF_ERROR);return;}
    if(!wf.ap && links.wifi!=NET_UP){
        if(wf.phase==WF_ON || (links.wifi!=NET_JOIN && links.wifi!=NET_SCAN))wf_close(WF_NEED_WIFI);
        return;
    }
    if(wf.ap && !wf_ap_driver && !wf_hotspot()){wf_close(WF_ERROR);return;}
    esp_netif_ip_info_t addr;
    if(esp_netif_get_ip_info(wf.ap?net:wrist_net,&addr)!=ESP_OK || !addr.netmask.addr ||
       !lan_private(addr.ip.addr) || (!wf.ap && !atomic_load(&has_ip))){
        wf_close(WF_NEED_WIFI);return;
    }
    if(wf.phase==WF_ON){
        if(wf_addr!=addr.ip.addr||wf_mask!=addr.netmask.addr){wf_close(WF_NEED_WIFI);return;}
        if(wf_expired()){wf_close(WF_EXPIRED);return;}
        wf_progress(&wf);wf_publish();return;
    }
    if(!music_release_card())return;
    if(esp_pm_lock_create(ESP_PM_NO_LIGHT_SLEEP,0,"wf",&wf_pm)!=ESP_OK){wf_close(WF_ERROR);return;}
    if(esp_pm_lock_acquire(wf_pm)!=ESP_OK){esp_pm_lock_delete(wf_pm);wf_pm=NULL;wf_close(WF_ERROR);return;}
    if(bsp_sdcard_mount()!=ESP_OK){wf_close(WF_NO_CARD);return;}
    wf_card=true;wf_addr=addr.ip.addr;wf_mask=addr.netmask.addr;
    snprintf(wf.ip,sizeof wf.ip,IPSTR,IP2STR(&addr.ip));
    snprintf(wf.pin,sizeof wf.pin,"%08lu",(unsigned long)(esp_random()%100000000));
    if(!wf.ap && esp_wifi_get_ps(&wf_old_ps)==ESP_OK && esp_wifi_set_ps(WIFI_PS_NONE)==ESP_OK)wf_tuned=true;
    if(!wf_listen(&wf,wf_addr,wf_mask)){wf_close(WF_ERROR);return;}
    wf.phase=WF_ON;wf_publish();
}
