#include "internal.h"

#ifdef WATCH206_MQTT
#include "mq_view.h"
static int remote_code=-1,remote_pct=-1;
void mq_codex(int code,int pct){
    if(code==remote_code && pct==remote_pct)return;
    remote_code=code;remote_pct=pct;
    watch_bridge_changed();
}
#endif
static bridge_snapshot last;
static unsigned selected,waiting[BR_TASKS],queue_serial;
static int month,day,hour,minute;
static bool online,stale;
static lv_timer_t *expiry;
static uint64_t reset;

unsigned bridge_index(void){return selected;}
unsigned bridge_state(void){
#ifdef WATCH206_MQTT
    if(remote_code>=0)return remote_code==5?BR_UNKNOWN:(unsigned)remote_code;
#endif
    if(!online)return BR_OFFLINE;
    return stale?BR_STALE:last.tasks[selected].state;
}
const char *bridge_status(bool abbreviated){
#ifdef WATCH206_MQTT
    if(remote_code==5)return abbreviated?"待机":"空闲";
#endif
    static const char *names[]={"未知","运行中","等待用户","失败","已完成","已断开","已过期"};
    unsigned state=bridge_state();
    return abbreviated && state==BR_WAITING?"等待":names[state];
}
const char *bridge_title(void){
#ifdef WATCH206_MQTT
    if(remote_code>=0)return "Codex";
#endif
    static const char *titles[]={"编译手表固件","检查显示效果","整理测试记录"};
    return online && !stale?titles[selected]:"未知";
}
int bridge_quota(void){
#ifdef WATCH206_MQTT
    if(remote_code>=0)return remote_pct;
#endif
    return online && !stale && last.primary_used>=0?100-last.primary_used:-1;
}
uint64_t bridge_reset(void){return reset;}
void bridge_select(int delta){
    selected=(selected+(delta<0?BR_TASKS-1:1))%BR_TASKS;
    watch_bridge_changed();
}
void bridge_disconnect(void){
    online=false;
    reset=0;
    if(expiry)lv_timer_pause(expiry);
    watch_bridge_changed();
}
static void timeout(lv_timer_t *timer){
    (void)timer;
    bridge_refresh();
}
// Schedule at most one deadline, including when the page isn't mounted.
static void refresh(bool notify){
    if(!online || stale)return;
    uint64_t age=svc_mono_ms()-last.sampled_ms;
    stale=age>=BR_TTL_MS;
    uint64_t wall=svc_wall_ms();
    uint64_t previous=reset;
    reset=!stale && wall && last.reset_utc>wall/1000?last.reset_utc:0;
    if(stale)lv_timer_pause(expiry);
    else{
        uint32_t delay=BR_TTL_MS-(uint32_t)age;
        if(reset && reset*1000-wall<delay)delay=(uint32_t)(reset*1000-wall);
        lv_timer_set_period(expiry,delay);
        lv_timer_reset(expiry);
        lv_timer_resume(expiry);
    }
    if(notify && (stale || previous!=reset))watch_bridge_changed();
}
void bridge_refresh(void){refresh(true);}
bool bridge_receive(const bridge_snapshot *packet,bool demo_authorized){
    if(!data.demo || !demo_authorized || !packet || packet->version!=BR_VERSION ||
       packet->sequence<=last.sequence || packet->sampled_ms<last.sampled_ms ||
       svc_mono_ms()-packet->sampled_ms>=BR_TTL_MS ||
       packet->primary_used < -1 || packet->primary_used>100 ||
       packet->reset_utc>UINT64_MAX/1000)return false;
    unsigned completed=0;
    for(unsigned i=0;i<BR_TASKS;i++){
        bridge_task old=last.tasks[i],next=packet->tasks[i];
        if(!next.turn || next.turn<old.turn || next.state>BR_DONE)return false;
        if(old.turn==next.turn && old.state>=BR_FAILED && old.state!=next.state)return false;
        if(last.sequence && next.state==BR_DONE && (next.turn!=old.turn || old.state!=BR_DONE))completed++;
    }
    if(!expiry)expiry=lv_timer_create(timeout,BR_TTL_MS,NULL);
    if(!expiry)return false;
    for(int i=0;i<BR_TASKS;i++){
        if(packet->tasks[i].state!=BR_WAITING)waiting[i]=0;
        else if(!waiting[i] || last.tasks[i].turn!=packet->tasks[i].turn)waiting[i]=++queue_serial;
    }
    month=data.month;day=data.day;hour=data.hour;minute=data.minute;
    last=*packet;
    online=true;
    stale=false;
    refresh(false);
    watch_bridge_changed();
    for(unsigned i=0;i<completed;i++)shell_notify(NOTICE_BUILD);
    return true;
}
void bridge_expire(void){
    if(!online)return;
    stale=true;
    reset=0;
    lv_timer_pause(expiry);
    watch_bridge_changed();
}

void bridge_summary(char *title,char *value){
#ifdef WATCH206_MQTT
    if(remote_code>=0){
        if(remote_pct<0)strcpy(title,"暂无额度");
        else snprintf(title,100,"剩余额度 %d%%",remote_pct);
        strcpy(value,bridge_status(false));return;
    }
#endif
    if(!last.sequence){strcpy(title,"暂无数据");strcpy(value,"—");return;}
    if(!online || stale){
        if(data.day==day && data.month==month)snprintf(title,100,"上次更新 %02d:%02d",hour,minute);
        else snprintf(title,100,"%d/%d %02d:%02d",month,day,hour,minute);
        strcpy(value,online?"数据过期":"已断开");return;
    }
    unsigned manual=selected,first=UINT32_MAX;
    for(unsigned i=0;i<BR_TASKS;i++)if(waiting[i] && waiting[i]<first){first=waiting[i];selected=i;}
    strcpy(title,bridge_title());strcpy(value,bridge_status(false));selected=manual;
}
