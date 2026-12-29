#include "battery_monitor.h"
#include "services.h"
#include <string.h>

#include <stdio.h>
#if !defined(ESP_PLATFORM) || !defined(WATCH206_MUSIC)
#ifndef WATCH206_BATTERY_TEST
bool battery_tf_request(const char *csv){(void)csv;return false;}
bat_tf_state battery_tf_result(void){return BAT_TF_NO_CARD;}
bool battery_tf_busy(void){return false;}
#endif
#endif
static battery_point hist[BAT_HISTORY];
static battery_metrics metrics;
static uint64_t screen_since,last_sample,run_start,last_record,last_flush;
static unsigned run_percent,interval=5;
static uint32_t latest_quarter,light_prev;
static bool tracking,requested,pending,writing;
static bat_tf_state status;
static char batch[BAT_CSV_CAP];
static size_t batch_len;
static bool initialized,screen_started,lit,aod,last_wifi,last_ble,light_started,run_valid;

void battery_monitor_init(void){
    memset(&metrics,0,sizeof metrics);metrics.percent=BAT_UNKNOWN;
    memset(hist,0,sizeof hist);
    latest_quarter=0;screen_started=light_started=run_valid=false;
    last_sample=run_start=last_record=last_flush=0;run_percent=0;initialized=true;
    uint8_t preference=5;
    if(svc_read(28,&preference,1)!=1 || (preference!=1 && preference!=5 && preference!=15))preference=5;
    interval=preference;tracking=requested=pending=writing=false;status=BAT_TF_OFF;batch_len=0;batch[0]=0;
}
bool battery_monitor_enabled(void){return tracking;}
bool battery_monitor_requested(void){return requested;}
bat_tf_state battery_monitor_status(void){return status;}
unsigned battery_monitor_interval(void){return interval;}
void battery_monitor_cycle_interval(void){
    interval=interval==1?5:interval==5?15:1;
    uint8_t preference=interval;svc_write(28,&preference,1);
}
static void reset_run(uint64_t now){
    screen_since=now;last_sample=run_start=0;light_started=run_valid=false;
    metrics.estimate_valid=false;
}
static void submit_batch(bool flush){
    if(pending || battery_tf_busy())return;
    if(battery_tf_request(flush?batch:"")){pending=true;writing=flush;status=BAT_TF_PENDING;}
    else {status=battery_tf_result()==BAT_TF_NO_CARD?BAT_TF_NO_CARD:BAT_TF_ERROR;requested=false;tracking=false;}
}
void battery_monitor_enable(bool on,uint64_t now){
    if(on==requested)return;
    requested=on;tracking=false;reset_run(now);status=on?BAT_TF_PENDING:BAT_TF_OFF;
    if(on){batch_len=0;batch[0]=0;last_record=last_flush=0;if(!pending){if(battery_tf_busy())status=BAT_TF_BUSY;else submit_batch(false);}}
    else if(!pending && batch_len && !battery_tf_busy())submit_batch(true);
    if(!on)status=BAT_TF_OFF;
}
static void poll_media(uint64_t now){
    if(pending){
        bat_tf_state result=battery_tf_result();
        if(result==BAT_TF_PENDING)return;
        pending=false;if(writing && result==BAT_TF_READY){batch_len=0;batch[0]=0;last_flush=now;}
        if(!requested){status=BAT_TF_OFF;return;}
        status=result;
        if(result!=BAT_TF_READY){tracking=false;reset_run(now);if(result==BAT_TF_NO_CARD || result==BAT_TF_ERROR){requested=false;batch_len=0;batch[0]=0;}return;}
        if(!tracking){tracking=true;reset_run(now);last_flush=now;}
    }
    if(!requested)return;
    if(battery_tf_busy()){
        if(tracking){tracking=false;reset_run(now);}status=BAT_TF_BUSY;return;
    }
    if(!tracking){submit_batch(batch_len>0);return;}
    if(status==BAT_TF_BUSY)status=BAT_TF_READY;
}
void battery_monitor_screen(uint64_t now,bool on,bool ambient){
    if(!initialized)return;
    ambient=on && ambient;
    if(tracking && !battery_tf_busy() && screen_started && now>=screen_since){
        uint64_t elapsed=now-screen_since;
        if(aod)metrics.screen_aod_ms+=elapsed;
        else if(lit)metrics.screen_on_ms+=elapsed;
        else metrics.screen_off_ms+=elapsed;
        if(on && !lit)metrics.screen_wakes++;
    }
    lit=on;aod=ambient;screen_since=now;screen_started=true;
}
static bool usable(const battery_point *p,uint32_t q){
    return p->quarter==q && p->percent<=BAT_UNKNOWN && p->state<=BAT_EXTERNAL && p->mv<=5000;
}
bool battery_monitor_history(unsigned ago,battery_point *point){
    if(!point || ago>=BAT_HISTORY || latest_quarter<=ago)return false;
    uint32_t q=latest_quarter-ago;
    if(!usable(&hist[q%BAT_HISTORY],q))return false;
    *point=hist[q%BAT_HISTORY];
    return true;
}
void battery_monitor_sample(uint64_t now,uint64_t wall,unsigned percent,unsigned mv,
                           bat_state state,bool wifi,bool ble,bool supported,uint32_t light_ms){
    if(!initialized)return;
    poll_media(now);
    if(!tracking || battery_tf_busy()){
        metrics.percent=percent<=100?percent:BAT_UNKNOWN;
        metrics.mv=(mv>=2500 && mv<=4500)?mv:0;metrics.state=state;
        metrics.estimate_valid=false;
        return;
    }
    if(last_sample && now>=last_sample && now-last_sample<=120000){
        if(last_wifi)metrics.radio_wifi_ms+=now-last_sample;
        if(last_ble)metrics.radio_ble_ms+=now-last_sample;
    }
    last_wifi=wifi;last_ble=ble;
    if(supported && light_started)metrics.light_sleep_ms+=(uint32_t)(light_ms-light_prev);
    light_started=supported;light_prev=light_ms;metrics.light_supported=supported;
    if(percent>100)percent=BAT_UNKNOWN;
    if(mv<2500 || mv>4500)mv=0;
    // A discharge estimate requires a continuous, noncharging run. No
    // estimate crosses a telemetry gap, reset, charging, gauge increase.
    if(state!=BAT_DISCHARGE || percent==BAT_UNKNOWN)run_valid=false;
    else if(!run_valid || now<last_sample || now-last_sample>120000 || percent>metrics.percent){
        run_valid=true;run_start=now;run_percent=percent;
    }
    metrics.percent=percent;metrics.mv=mv;metrics.state=state;
    metrics.estimate_valid=false;
    if(run_valid && now>=run_start && now-run_start>=3600000 && run_percent>=percent+2){
        uint64_t duration=now-run_start,drop=run_percent-percent;
        metrics.rate_tenths=(unsigned)(drop*36000000ull/duration);
        metrics.remaining_minutes=(unsigned)((uint64_t)percent*duration/drop/60000);
        metrics.estimate_valid=metrics.rate_tenths!=0;
    }
    last_sample=now;
    // The existing power observation drives recording. Never schedule a wake for TF.
    if(pending || (last_record && now-last_record < (uint64_t)interval*60000))return;
    last_record=now?now:1;
    battery_metrics snapshot=battery_monitor_metrics(now);
    int n=snprintf(batch+batch_len,sizeof batch-batch_len,
        "%llu,%llu,%u,%u,%u,%llu,%llu,%llu,%llu,%u,%llu,%llu\n",
        (unsigned long long)wall,(unsigned long long)now,percent,mv,state,
        (unsigned long long)snapshot.screen_on_ms,(unsigned long long)snapshot.screen_off_ms,
        (unsigned long long)snapshot.screen_aod_ms,(unsigned long long)snapshot.light_sleep_ms,
        snapshot.screen_wakes,(unsigned long long)snapshot.radio_wifi_ms,(unsigned long long)snapshot.radio_ble_ms);
    if(n>0 && (size_t)n<sizeof batch-batch_len)batch_len+=(size_t)n;
    else {batch[batch_len]=0;submit_batch(true);return;}
    if(wall>=1704067200000ull && wall/900000<UINT32_MAX){
        uint32_t q=(uint32_t)(wall/900000);
        if(latest_quarter && q<latest_quarter){memset(hist,0,sizeof hist);latest_quarter=0;}
        hist[q%BAT_HISTORY]=(battery_point){q,(uint16_t)mv,(uint8_t)percent,(uint8_t)state};
        latest_quarter=q;
    }else latest_quarter=0;
    // Batch at most every 15 min, earlier only if nearly full.
    if(now-last_flush>=900000 || batch_len> sizeof batch-180)submit_batch(true);
}
battery_metrics battery_monitor_metrics(uint64_t now){
    battery_metrics out=metrics;
    if(!initialized)out.percent=BAT_UNKNOWN;
    if(tracking && !battery_tf_busy() && screen_started && now>=screen_since){
        if(aod)out.screen_aod_ms+=now-screen_since;
        else if(lit)out.screen_on_ms+=now-screen_since;
        else out.screen_off_ms+=now-screen_since;
    }
    return out;
}
