#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "battery_monitor.h"
#include "services.h"
static unsigned writes,requests;static bool available,busy;
static bat_tf_state result;
static char contents[4096];static uint8_t pref=5;
size_t svc_read(unsigned key,void *dst,size_t cap){assert(key==28 && cap>=1);*(uint8_t*)dst=pref;return 1;}
bool svc_write(unsigned key,const void *src,size_t n){assert(key==28 && n==1);pref=*(uint8_t*)src;writes++;return true;}
bool battery_tf_busy(void){return busy;}
bat_tf_state battery_tf_result(void){return result;}
bool battery_tf_request(const char *csv){assert(!busy);requests++;result=available?BAT_TF_READY:BAT_TF_NO_CARD;if(available&&*csv){assert(strlen(contents)+strlen(csv)<sizeof contents);strcat(contents,csv);}return true;}
static uint64_t start=1798108200000ull;
static void sample(unsigned minutes,unsigned percent,bat_state state){
    battery_monitor_sample((uint64_t)minutes*60000,start+(uint64_t)minutes*60000,percent,3700,state,true,false,true,minutes*20000);
}
int main(void){
    battery_monitor_init();assert(!battery_monitor_enabled());
    battery_monitor_enable(true,0);sample(1,80,BAT_DISCHARGE);assert(!battery_monitor_enabled() && battery_monitor_status()==BAT_TF_NO_CARD);
    available=true;battery_monitor_enable(true,60000);sample(1,80,BAT_DISCHARGE);assert(battery_monitor_enabled());
    battery_monitor_screen(61000,true,false);battery_monitor_screen(62000,false,false);battery_monitor_screen(63000,true,true);battery_monitor_screen(64000,true,false);
    for(unsigned i=2;i<=61;i++)sample(i,80-(i-1)/15,BAT_DISCHARGE);
    battery_metrics m=battery_monitor_metrics(3660000);
    assert(m.estimate_valid && m.rate_tenths==40 && m.remaining_minutes==1140);
    assert(m.screen_off_ms==1000 && m.screen_aod_ms==1000 && m.screen_wakes==1);
    assert(m.light_sleep_ms==1200000 && !writes && strlen(contents)>100);
    sample(62,77,BAT_CHARGING);assert(!battery_monitor_metrics(3720000).estimate_valid);
    battery_monitor_cycle_interval();assert(pref==15);battery_monitor_cycle_interval();assert(pref==1);
    busy=true;unsigned before=requests;sample(63,77,BAT_DISCHARGE);
    assert(!battery_monitor_enabled() && battery_monitor_status()==BAT_TF_BUSY && requests==before);
    busy=false;sample(64,77,BAT_DISCHARGE);sample(65,77,BAT_DISCHARGE);assert(battery_monitor_enabled());
    battery_monitor_enable(false,3900000);sample(66,76,BAT_DISCHARGE);assert(!battery_monitor_enabled());
    battery_monitor_init();assert(!battery_monitor_enabled() && battery_monitor_interval()==1);
    available=true;battery_monitor_enable(true,3900000);sample(66,76,BAT_DISCHARGE);
    available=false;for(unsigned i=67;i<=82;i++)sample(i,75,BAT_DISCHARGE);
    assert(!battery_monitor_enabled() && battery_monitor_status()==BAT_TF_NO_CARD);
    puts("PASS default off, no TF, TF probe, CSV batch, rates, charge exclusion, preference, pause, resume, removal");
}
