#include "services.h"
#include "watch.h"
#include "lvgl.h"

static svc_platform io;
static uint64_t (*civil_clock)(void);
void svc_bind_local(uint64_t (*local_clock)(void)){civil_clock=local_clock;}
uint64_t svc_local_ms(void){return civil_clock?civil_clock():svc_wall_ms();}
static struct {svc_listener fn;unsigned mask;} listeners[12];
void svc_bind(svc_platform platform){io=platform;}
uint64_t svc_mono_ms(void){
    if(io.mono)return io.mono();
    static uint64_t extended;
    extended+=(uint32_t)(lv_tick_get()-(uint32_t)extended);
    return extended;
}
uint64_t svc_wall_ms(void){return io.wall?io.wall():0;}
size_t svc_read(unsigned key,void *dst,size_t cap){
    return key && key<STORE_LIMIT && dst && cap && io.read?io.read(key,dst,cap):0;
}
bool svc_write(unsigned key,const void *src,size_t n){
    return key && key<STORE_LIMIT && src && n && io.write && io.write(key,src,n);
}
bool svc_load_preferences(unsigned key){
    if(key!=STORE_OPTIONS && key!=STORE_FACE)return false;
    uint64_t value=0;
    size_t n=svc_read(key,&value,sizeof value);
    if(key==STORE_OPTIONS)return n==4 && system_restore((uint32_t)value);
    return (n==4 || (n==8 && value>>32)) && watch_restore(value);
}
bool svc_save_preferences(unsigned key){
    if(key==STORE_OPTIONS){
        uint32_t v=system_options();return svc_write(key,&v,sizeof v);
    }
    uint64_t v=watch_preferences();
    return key==STORE_FACE && svc_write(key,&v,sizeof v);
}
bool svc_subscribe(svc_listener fn,unsigned mask){
    if(!fn || !mask)return false;
    int open=-1;
    for(int i=0;i<12;i++){
        if(listeners[i].fn==fn){listeners[i].mask=mask;return true;}
        if(open<0 && !listeners[i].fn)open=i;
    }
    if(open<0)return false;
    listeners[open].fn=fn;listeners[open].mask=mask;return true;
}
void svc_unsubscribe(svc_listener fn){
    for(int i=0;i<12;i++)if(listeners[i].fn==fn)listeners[i].fn=NULL;
}
void svc_publish(unsigned event,unsigned value){
    if(io.record)io.record(event,value);
    for(int i=0;i<12;i++)if(listeners[i].fn && (listeners[i].mask&event))
        listeners[i].fn(event&listeners[i].mask);
}
// Little-endian 32-bit words. Keep the wall anchor independent of the LVGL tick.
static uint32_t checksum(const uint32_t *v){
    uint32_t sum=2166136261u;
    for(int i=0;i<6;i++)sum=(sum^v[i])*16777619u;
    return sum;
}
bool svc_timer_save(unsigned duration,uint32_t left,bool running){
    uint64_t wall=svc_wall_ms();
    uint32_t v[]={0x544d0001,duration,left,running,(uint32_t)wall,(uint32_t)(wall>>32),0};
    v[6]=checksum(v);
    return svc_write(STORE_TIMER,v,sizeof v);
}
bool svc_timer_load(unsigned *duration,uint32_t *left,bool *running,bool *expired){
    uint32_t v[7];
    if(svc_read(STORE_TIMER,v,sizeof v)!=sizeof v || v[0]!=0x544d0001 ||
       v[6]!=checksum(v) || !v[1] || v[1]>86399 || v[2]>1000*v[1] ||
       v[3]>1 || (v[3]&&!v[2]))return false;
    uint64_t now=svc_wall_ms(),then=v[4]|((uint64_t)v[5]<<32);
    uint64_t elapsed=v[3] && then && now>then?now-then:0;
    *duration=v[1];*left=elapsed>=v[2]?0:v[2]-elapsed;
    *expired=v[3] && !*left;*running=v[3] && *left;
    return true;
}
