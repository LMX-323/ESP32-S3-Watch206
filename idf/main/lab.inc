#ifndef WATCH206_DAILY
#include "steps.h"
#endif
#include "driver/usb_serial_jtag.h"
#include "driver/usb_serial_jtag_vfs.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_random.h"
#include "lwip/sockets.h"
#include <fcntl.h>
#include <string.h>
#include <stdarg.h>

#ifndef WATCH206_DAILY
extern unsigned watch_transition_ms;
#define CAP 8192
#define PARAMS "%d %d %d %d %d"
#define VALUES(p) (p).hz,(p).threshold,(p).filter,(p).gap,(p).motion
typedef struct {
    unsigned ms,steps,mark,touches,fps,heap,battery,rev;
    int16_t raw[6],x,y;
    tuning p;
} record_t;
static record_t *ring;
static SemaphoreHandle_t guard;
static i2c_master_dev_handle_t imu;
static uint8_t saved_regs[4];
static bool running;
static unsigned head,epoch,rev,errors;
static tuning cfg=BASELINE;
static detector ped;
static int64_t deadline;
static bool write_reg(uint8_t r,uint8_t v){
    uint8_t a[]={r,v};
    return i2c_master_transmit(imu,a,2,40)==ESP_OK;
}
static bool restore_imu(void){
    bool ok=write_reg(8,0);
    for(int i=0;i<3;i++)ok=write_reg(i+2,saved_regs[i]) && ok;
    return write_reg(8,saved_regs[3]) && ok;
}
static bool start_imu(void){
    if(!imu)imu=sensor_at(0x6b);
    uint8_t id;
    if(!reg_read(imu,0,&id,1)||id!=5)return false;
    for(int i=0;i<4;i++)if(!reg_read(imu,i==3?8:i+2,saved_regs+i,1))return false;
    if(write_reg(8,0)&&write_reg(2,0x40)&&write_reg(3,0x16)&&write_reg(4,0x56)&&write_reg(8,3))return true;
    restore_imu();
    return false;
}
static void sampling(void *arg){
    int64_t next=0,last=0;
    unsigned prev=0,session=0;
    record_t s={0};
    for(;;){
        xSemaphoreTake(guard,portMAX_DELAY);
        if(!running){
            xSemaphoreGive(guard);
            ulTaskNotifyTake(pdTRUE,portMAX_DELAY);
            continue;
        }
        int64_t now=mono_ms();
        if(session!=epoch){
            session=epoch;next=last=now;
            s=(record_t){.battery=101,.x=-1,.y=-1};
            if(lvgl_port_lock(20)){prev=frames;lvgl_port_unlock();}
        }
        if(now>=next){
            next=now+1000/cfg.hz;
            if(reg_read(imu,0x35,(uint8_t*)s.raw,12)){
                s.ms=now;s.p=cfg;s.rev=rev;
                s.mark=detect_step(&ped,cfg,s.ms,s.raw[0],s.raw[1],s.raw[2]);
                s.steps=ped.count;
                s.heap=esp_get_free_heap_size();
                if(lvgl_port_lock(10)){
                    s.touches=presses;s.battery=live.battery;
                    lv_point_t pt;lv_indev_get_point(input,&pt);
                    s.x=pt.x;s.y=pt.y;
                    if(now-last>=1000){
                        s.fps=(frames-prev)*1000/(now-last);prev=frames;last=now;
                    }
                    if(live.steps!=s.steps || !live.goal){
                        live.steps=s.steps;live.goal=8000;
                        lv_timer_ready(clock_timer);
                    }
                    lvgl_port_unlock();
                }
                ring[head++%CAP]=s;
            }else errors++;
        }
        int delay=next-(int64_t)mono_ms();
        xSemaphoreGive(guard);
        vTaskDelay(pdMS_TO_TICKS(delay>10?delay:10));
    }
}
static TaskHandle_t sampler;
static esp_netif_t *net;
#else
#ifndef WATCH206_IOS
enum { running=0 };
#endif
#endif
static int listener=-1,peer=-1;
static bool wifi_init,authenticated;
static char secret[33];
static int64_t peer_until,ap_until;
#ifdef WATCH206_IOS
#include "lan_records.inc"
static bool lan_quick;
#endif
static void disconnect_peer(void){
#ifdef WATCH206_IOS
    if(lan_active)lan_clear_peer();
#endif
    if(peer>=0)close(peer);
    peer=-1;authenticated=false;
}
static void radio_off(void){
    disconnect_peer();
    if(listener>=0)close(listener);
    listener=-1;
#ifdef WATCH206_IOS
    lan_active=lan_quick=false;
    mbedtls_platform_zeroize(lan_key,sizeof lan_key);
#endif
    if(wifi_init){
        esp_wifi_stop();
        esp_wifi_deinit();
        wifi_init=false;
    }
    memset(secret,0,sizeof secret);
}
#if !defined(WATCH206_DAILY) || defined(WATCH206_IOS)
static bool radio_on(char *pass,char *token){
    if(!net){
        esp_err_t err=esp_netif_init();
        if(err!=ESP_OK && err!=ESP_ERR_INVALID_STATE)return false;
        err=esp_event_loop_create_default();
        if(err!=ESP_OK && err!=ESP_ERR_INVALID_STATE)return false;
        net=esp_netif_create_default_wifi_ap();
        if(!net)return false;
    }
    wifi_init_config_t init=WIFI_INIT_CONFIG_DEFAULT();
    init.nvs_enable=false;
    if(esp_wifi_init(&init)!=ESP_OK)return false;
    wifi_init=true;
    wifi_config_t ap={.ap={.ssid="Watch206-B14",.max_connection=1,.authmode=WIFI_AUTH_WPA2_PSK,.channel=6}};
    memcpy(ap.ap.password,pass,24);
    if(esp_wifi_set_storage(WIFI_STORAGE_RAM)!=ESP_OK || esp_wifi_set_mode(WIFI_MODE_AP)!=ESP_OK ||
       esp_wifi_set_config(WIFI_IF_AP,&ap)!=ESP_OK || esp_wifi_start()!=ESP_OK)return false;
    struct sockaddr_in addr={.sin_family=AF_INET,.sin_port=htons(20614),.sin_addr.s_addr=inet_addr("192.168.4.1")};
    listener=socket(AF_INET,SOCK_STREAM,0);
    if(listener<0 || bind(listener,(void*)&addr,sizeof addr) || listen(listener,1) ||
       fcntl(listener,F_SETFL,O_NONBLOCK)<0)return false;
    memcpy(secret,token,32);
    ap_until=mono_ms()+900000;
    return true;
}
#endif
typedef struct {char buf[336];unsigned n;bool bad;} line_t;
static line_t serial_line,remote_line;
static void reply(bool wifi,unsigned id,const char *fmt,...) __attribute__((format(printf,3,4)));
static void reply(bool wifi,unsigned id,const char *fmt,...){
    char buf[300];
    int n=snprintf(buf,sizeof buf,"!%u ",id);
    va_list args;
    va_start(args,fmt);
    n+=vsnprintf(buf+n,sizeof buf-n,fmt,args);
    va_end(args);
    if(n<0 || n>=sizeof buf-1)return;
    buf[n++]='\n';
    if(wifi){
#ifdef WATCH206_IOS
        if(lan_active){
            if(!lan_send(buf,n))disconnect_peer();
            return;
        }
#endif
        if(send(peer,buf,n,0)!=n)disconnect_peer();
    }else usb_serial_jtag_write_bytes(buf,n,pdMS_TO_TICKS(50));
}
static bool numeric(const char *s){
    return s && *s && strlen(s)<=9 && strspn(s,"0123456789")==strlen(s);
}
static bool hex_key(char *s,size_t n){
    return strlen(s)==n && strspn(s,"0123456789abcdef")==n;
}
#ifdef WATCH206_MCP
#ifdef WATCH206_WIRELESS
static bool wireless_net(void);
#endif
#include "wrist.inc"
#endif
#ifdef WATCH206_WIRELESS
#include "wireless.h"
#include "phone_ble.inc"
#include "mbedtls/platform_util.h"
#include "wireless.inc"
#endif
#ifdef WATCH206_FRAME_TEST
#include "frame_test.inc"
#endif
#ifdef WATCH206_IOS
static bool debug_close(void){
    if(!debug_enabled)return true;
    xSemaphoreTake(guard,portMAX_DELAY);
    bool ok=!running || restore_imu();
    running=false;
    if(lvgl_port_lock(100)){
        watch_transition_ms=saved_motion;
        lvgl_port_unlock();
        cfg=(tuning)BASELINE;
        rev++;
        debug_enabled=false;
        free(ring);ring=NULL;head=epoch=errors=0;
    }else {ok=false;debug_until=mono_ms();} // retry cleanup if LVGL was busy
    xSemaphoreGive(guard);

    return ok;
}
#include "lan.inc"
#include "quick.inc"
#endif
static void command(bool w,char *line){
    if(*line!='@')return;
    char *v[7],*ctx,*s=strtok_r(line+1," ",&ctx);
    if(!numeric(s))return;
    unsigned id=atoi(s);
    int n=0;
    while((s=strtok_r(NULL," ",&ctx))){
        if(n==7)return;
        v[n++]=s;
    }
    if(!n)return;
#define IS(op,len) (n==(len) && !strcmp(v[0],op))
#ifdef WATCH206_MUSIC
    if(transfer_active() && (!strcmp(v[0],"PAIR") || !strcmp(v[0],"WRIST") || !strcmp(v[0],"WIFISCAN") ||
       !strcmp(v[0],"ENABLE") || !strcmp(v[0],"LAN"))){reply(w,id,"ERR BUSY");return;}
#endif
    if(w && !authenticated){
        if(!IS("AUTH",2)||!hex_key(v[1],32)||memcmp(v[1],secret,32)){disconnect_peer();return;}
        authenticated=true;
        reply(w,id,"OK");
        return;
    }
    if(w)peer_until=mono_ms()+15000;
#ifndef WATCH206_FRAME_TEST
    // Read-only USB diagnostics; no access from the LAN.
    if(!w && IS("PERF",1)){
        if(!lvgl_port_lock(100)){reply(false,id,"ERR LOCK");return;}
        unsigned rendered=frames, complete=atomic_load(&dma_frames), last=atomic_load(&dma_last_ms);
        unsigned page=watch_current(), asleep=watch_asleep();
        lvgl_port_unlock();
        reply(false,id,"OK PERF %u %u %u %u %u",rendered,complete,last,page,asleep);
        return;
    }
    if(!w && IS("MEM",1)){
        const uint32_t in=MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT;
        const uint32_t dma=MALLOC_CAP_INTERNAL|MALLOC_CAP_DMA;
        const uint32_t ps=MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT;
        reply(false,id,"OK MEM %u %u %u %u %u %u %u %u %u",
            (unsigned)heap_caps_get_free_size(in),(unsigned)heap_caps_get_minimum_free_size(in),(unsigned)heap_caps_get_largest_free_block(in),
            (unsigned)heap_caps_get_free_size(dma),(unsigned)heap_caps_get_minimum_free_size(dma),(unsigned)heap_caps_get_largest_free_block(dma),
            (unsigned)heap_caps_get_free_size(ps),(unsigned)heap_caps_get_minimum_free_size(ps),(unsigned)heap_caps_get_largest_free_block(ps));
        return;
    }
#endif


#ifdef WATCH206_IOS
    // Local USB only; no extra Wi-Fi session, no private network identifiers.
    if(!w && IS("BATSTAT",1)){
        if(!lvgl_port_lock(100)){reply(false,id,"ERR LOCK");return;}
        battery_metrics m=battery_monitor_metrics(mono_ms());
        lvgl_port_unlock();
        reply(false,id,"OK BATSTAT %u %u %u %llu %llu %llu %u %d %llu %llu %llu %d %u %u",
              m.percent,m.mv,m.state,(unsigned long long)m.screen_on_ms,(unsigned long long)m.screen_off_ms,
              (unsigned long long)m.screen_aod_ms,m.screen_wakes,m.light_supported,
              (unsigned long long)m.light_sleep_ms,(unsigned long long)m.radio_wifi_ms,(unsigned long long)m.radio_ble_ms,
              m.estimate_valid,m.rate_tenths,m.remaining_minutes);
        return;
    }
    if(!w && IS("POWERPOLICY",1)){
        if(!lvgl_port_lock(100)){reply(false,id,"ERR LOCK");return;}
        unsigned enabled=system_saver(), requested=system_brightness(), effective=system_effective_brightness(),
                 seconds=system_effective_timeout(), mode=power_state(), asleep=watch_asleep();
        lvgl_port_unlock();
        reply(false,id,"OK POWERPOLICY %u %u %u %u %u %u",enabled,requested,effective,seconds,mode,asleep);
        return;
    }
#ifdef WATCH206_PANEL_SLEEP
    if(!w && IS("PANELSTAT",1)){
        if(!lvgl_port_lock(100)){reply(false,id,"ERR LOCK");return;}
        unsigned asleep=panel_dormant,pending=panel_sleep_pending;
        lvgl_port_unlock();
        reply(false,id,"OK PANELSTAT %u %u %u %u %u",asleep,pending,
            atomic_load(&panel_sleeps),atomic_load(&panel_wakes),atomic_load(&panel_errors));
        return;
    }
#endif
    // Read-only cumulative sleep counters. Disconnect USB between samples:
    // USB/JTAG may prevent automatic light sleep while connected.
    if(!w && IS("POWERSTAT",1)){
        if(!lvgl_port_lock(100)){reply(false,id,"ERR LOCK");return;}
        unsigned mode=power_state(),battery=live.battery;
        lvgl_port_unlock();
        reply(false,id,"OK POWERSTAT %llu %u %u %u %u",
            (unsigned long long)mono_ms(),atomic_load(&slept),atomic_load(&sleep_ms),mode,battery);
        return;
    }
    if(!w && IS("VIBTEST",1)){
        if(!motor_timer || atomic_load(&motor_samples)){reply(false,id,"ERR BUSY");return;}
        atomic_store(&motor_samples,25);
        vTaskDelay(pdMS_TO_TICKS(360));
        if(!lvgl_port_lock(200)){reply(false,id,"ERR BUSY");return;}
        board_vibrate();
        lvgl_port_unlock();
        reply(false,id,"OK VIBTEST");
        return;
    }
#endif
#ifdef WATCH206_FRAME_TEST
    if(!w && IS("FRAMETEST",1)){
        if(running || listener>=0 || atomic_load(&wrist_active))reply(false,id,"ERR BUSY");
        else frame_test(id);
        return;
    }
#endif
#ifdef WATCH206_MCP
    if(!w && IS("WRIST",5)){
#ifdef WATCH206_WIRELESS
        if(standalone){reply(false,id,"ERR BUSY");return;}
        if(atomic_load(&wrist_active)){reply(false,id,"ERR BUSY");return;}
        atomic_store(&has_ip,false);
        atomic_store(&disconnected,false);
        bool ok=wrist_begin(v);
        if(ok)wireless_connecting();
        reply(false,id,ok?"OK":"ERR WIFI");
#else
        reply(false,id,wrist_begin(v)?"OK":"ERR WIFI");
#endif
        return;
    }
    if(!w && IS("WRISTIP",1)){
        esp_netif_ip_info_t info={0};
        if(atomic_load(&wrist_active) && esp_netif_get_ip_info(wrist_net,&info)==ESP_OK && info.ip.addr)
            reply(false,id,"OK " IPSTR,IP2STR(&info.ip));
        else reply(false,id,"ERR OFFLINE");
        return;
    }
    if(!w && IS("WRISTOFF",1)){wrist_stop();reply(false,id,"OK");return;}
    if(!w && IS("WEATHER",1)){
        if(!lvgl_port_lock(200)){reply(false,id,"ERR BUSY");return;}
        char status[230];
        snprintf(status,sizeof status,
            "OK http=%d temp=%d sky=%d age_s=%lld page=%u face=%u asleep=%u frames=%u drawn=%s worker=%u start_fail=%u updates=%u",
            atomic_load(&weather_http_status),weather_last.celsius,weather_last.sky,
            weather_updated?(long long)((mono_ms()-weather_updated)/1000):-1LL,
            (unsigned)watch_current(),watch_face(),(unsigned)watch_asleep(),frames,watch_weather_drawn(),
            (unsigned)(weather_task!=NULL),weather_start_failures,weather_updates);
        lvgl_port_unlock();
        reply(false,id,"%s",status);
        return;
    }
    if(IS("PAIR",3) && atomic_load(&wrist_active)){reply(w,id,"ERR BUSY");return;}
#endif
    if(IS("HELLO",1)){
#ifdef WATCH206_IOS
#ifdef WATCH206_MQTT
        reply(w,id,"OK W206/1 %s IMU,TOUCH,STEPS,WRIST,WIFI,BLE,ANCS,AUTO_LS,AP,RING,TUNE,LAB2,LAN1,MQ1,TF4,QUICK1,WF1","9.2.2-B16-MCP2");
#else
        reply(w,id,"OK W206/1 %s IMU,TOUCH,STEPS,WRIST,WIFI,BLE,ANCS,AUTO_LS,AP,RING,TUNE,LAB2,LAN1,QUICK1",esp_app_get_description()->version);
#endif
#elif defined(WATCH206_DAILY) && defined(WATCH206_WIRELESS)
        reply(w,id,"OK W206/1 %s IMU,TOUCH,STEPS,WRIST,WIFI,BLE",esp_app_get_description()->version);
#elif defined(WATCH206_DAILY)
        reply(w,id,"OK W206/1 %s IMU,TOUCH,STEPS,WRIST",esp_app_get_description()->version);
#elif defined(WATCH206_WIRELESS)
        reply(w,id,"OK W206/1 %s IMU,TOUCH,AP,RING,TUNE,WIFI,BLE",esp_app_get_description()->version);
#else
        reply(w,id,"OK W206/1 %s IMU,TOUCH,AP,RING,TUNE",esp_app_get_description()->version);
#endif
        return;
    }
#ifdef WATCH206_DAILY
#ifdef WATCH206_IOS
    if(!w && IS("NETSTAT",1)){
        reply(false,id,"OK phase=%u aps=%d saved=%u internal=%u largest=%u",
              (unsigned)links.wifi,links.count,(unsigned)links.remembered,
              (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT),
              (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT));
        return;
    }
    if(!w && (IS("NETSCAN",1) || (IS("NETSCAN",2) && !strcmp(v[1],"JOIN")))){
        if(standalone || wifi_init || atomic_load(&wrist_active)
#ifdef WATCH206_MUSIC
           || transfer_active()
#endif
        ){reply(false,id,"ERR BUSY");return;}
        wireless_stop(NET_OFF);
        auto_join=n==2; // Explicit USB request to use the already saved network.
        if(!wireless_search())wireless_stop(NET_ERROR);
        reply(false,id,standalone?"OK":"ERR SCAN");
        return;
    }
    if(!w && IS("WEATHER",2) && !strcmp(v[1],"SHOW")){
        // Wake only the home face for a USB display check. Keep the normal timeout.
        if(!lvgl_port_lock(200)){reply(false,id,"ERR BUSY");return;}
        bool home=watch_current()==HOME;
        if(home && watch_asleep())watch_sleep(false);
        lvgl_port_unlock();
        reply(false,id,home?"OK":"ERR BUSY");
        return;
    }
    if(!w && IS("WEATHER",2) && !strcmp(v[1],"REFRESH")){
        static uint64_t allowed;
        if(links.wifi!=NET_UP){reply(false,id,"ERR OFFLINE");return;}
        if(mono_ms()<allowed){reply(false,id,"ERR BUSY");return;}
        allowed=mono_ms()+60000;
        weather_session(true);
        reply(false,id,weather_task?"OK":"ERR RETRY");
        return;
    }
    if(!w && IS("SYNC",1)){
        reply(false,id,"OK eligible=%u ack=%u failed=%u removed=%u matched=%u",
            atomic_load(&ios_allowed),atomic_load(&ios_acked),atomic_load(&ios_failed),
            atomic_load(&ios_removed),atomic_load(&ios_matched));
        return;
    }
    if(!w && IS("IOS",1)){
        reply(false,id,"OK connected=%d phase=%u received=%u retries=%u dropped=%u sleeps=%u sleep_ms=%u disconnects=%u reason=%u screen_off_rx=%u",
            (int)atomic_load(&phone_connected),atomic_load(&ios_status),atomic_load(&ios_delivered),
            atomic_load(&ios_retries),atomic_load(&ios_drops),atomic_load(&slept),atomic_load(&sleep_ms),
            atomic_load(&ios_lost),atomic_load(&ios_last_reason),atomic_load(&ios_sleep_rx));
        return;
    }
#endif
#ifndef WATCH206_IOS
    reply(w,id,"ERR COMMAND");
#endif
#endif
#ifdef WATCH206_IOS
    if(IS("EXIT",1)){
        bool ok=debug_close();
        reply(w,id,ok?"OK":"ERR RESTORE");if(wifi_init || lan_active)radio_off();
        return;
    }
    if(!w && IS("ENABLE",1)){
        if(!guard || !lvgl_port_lock(100)){reply(w,id,"ERR BUSY");return;}
        if(!debug_enabled)saved_motion=watch_transition_ms;
        lvgl_port_unlock();
        debug_enabled=true;
        debug_until=mono_ms()+900000;
        reply(w,id,"OK");
        return;
    }
    if(!debug_enabled){reply(w,id,"ERR DISABLED");return;}
    if(IS("GET",3))debug_until=mono_ms()+900000;
#endif
#if !defined(WATCH206_DAILY) || defined(WATCH206_IOS)
    if(!w && IS("PAIR",3) && hex_key(v[1],24) && hex_key(v[2],32)){
#ifdef WATCH206_WIRELESS
        if(standalone){reply(false,id,"ERR BUSY");return;}
#endif
        radio_off();
        if(radio_on(v[1],v[2]))reply(w,id,"OK");
        else {radio_off();reply(w,id,"ERR RADIO");}
        return;
    }
    if(IS("OFF",1)){reply(w,id,"OK");radio_off();return;}
    xSemaphoreTake(guard,portMAX_DELAY);
    const char *result="ERR COMMAND";
    if(IS("RUN",1)){
        if(!ring)ring=heap_caps_calloc(CAP,sizeof(record_t),MALLOC_CAP_SPIRAM);
        if(running)result="ERR BUSY";
        else if(!ring)result="ERR RAM";
        else if(!start_imu())result="ERR IMU";
        else{
            head=errors=0;epoch=1+esp_random()%999999998;
            ped=(detector){0};
            running=true;deadline=mono_ms()+900000;
#ifndef WATCH206_IOS
            xTaskNotifyGive(sampler);
#else
            debug_until=deadline+60000;
#endif
            result="OK";
        }
    }else if(IS("STOP",1)){
        result=(!running || restore_imu())?"OK":"ERR RESTORE";
        running=false;
    }else if(IS("SET",6)){
        result="ERR RANGE";
        if(numeric(v[1])&&numeric(v[2])&&numeric(v[3])&&numeric(v[4])&&numeric(v[5])){
            tuning p={atoi(v[1]),atoi(v[2]),atoi(v[3]),atoi(v[4]),atoi(v[5])};
            if(valid(p)){
                result="ERR UI";
                if(lvgl_port_lock(100)){
                    watch_transition_ms=p.motion;
                    lvgl_port_unlock();
                    cfg=p;rev++;result="OK";
                }
            }
        }
    }else if(IS("GET",3)&&numeric(v[1])&&numeric(v[2])){
        unsigned cursor=atoi(v[1])==epoch?(unsigned)atoi(v[2]):0;
        unsigned end=head,first=end>CAP?end-CAP:0;
        if(cursor<first||cursor>end)cursor=first;
        unsigned stop=cursor+24<end?cursor+24:end;
        xSemaphoreGive(guard);
        for(;cursor<stop;cursor++){
            xSemaphoreTake(guard,portMAX_DELAY);
            if(head-cursor>CAP){xSemaphoreGive(guard);break;}
            record_t r=ring[cursor%CAP];
            xSemaphoreGive(guard);
            reply(w,id,"D %u %u %d %d %d %d %d %d %u %u %u %d %d %u %u %u %u " PARAMS,
                cursor,r.ms,r.raw[0],r.raw[1],r.raw[2],r.raw[3],r.raw[4],r.raw[5],
                r.steps,r.mark,r.touches,r.x,r.y,r.fps,r.heap,r.battery,r.rev,VALUES(r.p));
            if(w && peer<0)return;
        }
        reply(w,id,"OK %u %u %u %d %u %u %d " PARAMS,epoch,cursor,end,running,errors,rev,wifi_init,VALUES(cfg));
        return;
    }
    xSemaphoreGive(guard);
    reply(w,id,"%s",result);
#endif
#undef IS
}
static void feed(line_t *l,bool w,char *buf,int n){
    for(int i=0;i<n;i++){
        char c=buf[i];
        if(c=='\n'){
            l->buf[l->n]=0;
            if(!l->bad)command(w,l->buf);
            memset(l,0,sizeof *l);
            if(w && peer<0)break;
        }else if(c<32||c>126||l->n>=sizeof(l->buf)-1)l->bad=true;
        else l->buf[l->n++]=c;
    }
}
static void lab_loop(void *arg){
    char buf[192];
#ifdef WATCH206_WIRELESS
    uint64_t next_poll=0;
    unsigned poll_ms=200;
#endif
    for(;;){
        TickType_t wait=listener>=0?pdMS_TO_TICKS(10):(running?pdMS_TO_TICKS(200):portMAX_DELAY);
#ifdef WATCH206_MCP
        if(atomic_load(&wrist_active)){
            if(mono_ms()>=wrist_expiry)wrist_stop();
            else if(wait==portMAX_DELAY)wait=pdMS_TO_TICKS(1000);
        }
        weather_poll_start();
#endif
#ifdef WATCH206_WIRELESS
        if(mono_ms()>=next_poll){
            wireless_poll();
            if(lvgl_port_lock(20)){
                poll_ms=policy_wireless_poll(system_saver(),watch_asleep(),
                    links.wifi==NET_OFF,links.ble==BLE_OFF,
                    listener>=0 || running
#ifdef WATCH206_MCP
                    || atomic_load(&wrist_active)
#endif
                );
                lvgl_port_unlock();
            }else poll_ms=200;
            next_poll=mono_ms()+poll_ms;
        }
        uint64_t now=mono_ms();
        unsigned until=next_poll>now?(unsigned)(next_poll-now):1;
        TickType_t bound=pdMS_TO_TICKS(until);
        if(!bound)bound=1;
        if(wait>bound)wait=bound;
        if(!arg)vTaskDelay(wait);
#endif
        int n=arg?usb_serial_jtag_read_bytes(buf,sizeof buf,wait):0;
        if(n>0)feed(&serial_line,false,buf,n);
        if(listener>=0 && mono_ms()>=ap_until){
#ifdef WATCH206_IOS
            if(lan_active)debug_close();
#endif
            radio_off();
        }
        if(listener>=0 && peer<0){
            peer=accept(listener,NULL,NULL);
            if(peer>=0){
                remote_line=(line_t){0};
                peer_until=mono_ms()+4000;
                if(fcntl(peer,F_SETFL,O_NONBLOCK)<0)disconnect_peer();
#ifdef WATCH206_IOS
                if(peer>=0 && lan_active && !lan_accept())disconnect_peer();
#endif
            }
        }
        if(peer>=0){
            n=recv(peer,buf,sizeof buf,0);
            if(!n || (n<0 && errno!=EAGAIN) || mono_ms()>=peer_until)disconnect_peer();
#ifdef WATCH206_IOS
            else if(n>0 && lan_active){
                if(!lan_receive(buf,n))disconnect_peer();
            }
#endif
            else if(n>0)feed(&remote_line,true,buf,n);
        }
#ifdef WATCH206_IOS
        if(debug_enabled && mono_ms()>=debug_until){debug_close();if(wifi_init || lan_active)radio_off();}
#endif
#if !defined(WATCH206_DAILY) || defined(WATCH206_IOS)
        if(running && mono_ms()>=deadline){
            xSemaphoreTake(guard,portMAX_DELAY);
            if(!restore_imu())errors++;
            running=false;
            xSemaphoreGive(guard);
        }
#endif
    }
}
static void lab_start(void){
    usb_serial_jtag_driver_config_t usb={.rx_buffer_size=512,.tx_buffer_size=4096};
    bool usb_ready=usb_serial_jtag_driver_install(&usb)==ESP_OK;
    if(usb_ready)usb_serial_jtag_vfs_use_driver();
#ifndef WATCH206_WIRELESS
    else return;
#endif
#ifdef WATCH206_DAILY
#ifdef WATCH206_IOS
    xTaskCreate(lab_loop,"mcp_usb",14336,usb_ready?(void*)1:NULL,3,NULL);
#else
    xTaskCreate(lab_loop,"mcp_usb",8192,usb_ready?(void*)1:NULL,3,NULL);
#endif
#else
    guard=xSemaphoreCreateMutex();
    if(guard && xTaskCreate(sampling,"imu",4096,NULL,4,&sampler)==pdPASS)
        xTaskCreate(lab_loop,"lab",8192,usb_ready?guard:NULL,3,NULL);
#endif
}

