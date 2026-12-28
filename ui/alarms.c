#include "internal.h"
#include "alarms.h"

enum { KEY=5, N=3, EDIT=240, SWITCH=243, HUP=246, MUP, HDOWN, MDOWN,
       MODE, DISCARD, COMMIT };
enum { ONCE, DAILY, WEEKDAY };
typedef struct {
    uint64_t due, snooze;
    uint16_t minute;
    uint8_t mode, enabled, ringing, reserved[3];
} entry;
typedef struct {
    uint32_t magic, hash;
    entry slots[N];
} record;
static record state;
static lv_timer_t *deadline;
static int editing=-1, next_edit=-1;
static entry draft;
static lv_obj_t *edit_time,*edit_rule;
static struct {lv_obj_t *time,*rule,*toggle;} rows[N];
static unsigned fired_minute[N];
static const char *modes[]={"仅一次","每天","工作日"};
#define DAY 86400000ULL
#define MAX_TIME 253402300800000ULL

static uint32_t checksum(const record *r){
    uint32_t hash=2166136261u;
    const uint8_t *p=(const uint8_t *)r->slots;
    for(size_t i=0;i<sizeof r->slots;i++)hash=(hash^p[i])*16777619u;
    return hash;
}
static void persist(void){
    state.hash=checksum(&state);
    svc_write(KEY,&state,sizeof state);
}
static bool valid(void){
    if(svc_read(KEY,&state,sizeof state)!=sizeof state ||
       state.magic!=0x414c0001 || checksum(&state)!=state.hash)return false;
    for(int i=0;i<N;i++){
        entry *a=&state.slots[i];
        if(a->minute>=1440 || a->mode>WEEKDAY || a->enabled>1 || a->ringing>1 ||
           a->due>=MAX_TIME || a->snooze>=MAX_TIME || (!a->enabled && a->due) ||
           (a->due && a->due%DAY!=a->minute*60000ULL) ||
           (a->snooze && a->ringing))return false;
    }
    return true;
}
static uint64_t after(const entry *a,uint64_t now){
    uint64_t day=now/DAY, offset=a->minute*60000ULL;
    if(day*DAY+offset<=now)day++;
    // Unix day zero is Thursday. Monday has index zero here.
    while(a->mode==WEEKDAY && (day+3)%7>=5)day++;
    return day*DAY+offset;
}
void alarms_resync(void){
    if(!deadline)return;
    lv_timer_pause(deadline);
    uint64_t now=svc_local_ms(), nearest=UINT64_MAX;
    if(!now || now>=MAX_TIME)return;
    bool changed=false;
    for(int i=0;i<N;i++){
        entry *a=&state.slots[i];
        bool fire=false;
        if(a->enabled && !a->due){a->due=after(a,now);changed=true;}
        if(a->due && a->due<=now){
            fire=true;
            a->enabled=a->mode!=ONCE;
            a->due=a->enabled?after(a,now):0;
        }
        if(a->snooze && a->snooze<=now)fire=true;
        if(fire){
            fired_minute[i]=now/60000%1440;
            a->snooze=0;a->ringing=1;
            changed=true;
            alert_show(true);
            shell_notify(NOTICE_ALARM);
        }
        if(a->due && a->due<nearest)nearest=a->due;
        if(a->snooze && a->snooze<nearest)nearest=a->snooze;
    }
    if(changed){
        persist();
        if(!watch_asleep() && watch_current()==ALARMS)request(ALARMS);
    }
    if(nearest!=UINT64_MAX){
        uint64_t delta=nearest-now;
        lv_timer_set_period(deadline,delta>INT32_MAX?INT32_MAX:(uint32_t)delta);
        lv_timer_reset(deadline);
        lv_timer_resume(deadline);
    }
}
static void expired(lv_timer_t *timer){(void)timer;alarms_resync();}
void alarms_init(void){
    if(!deadline)deadline=lv_timer_create(expired,1000,NULL);
    editing=next_edit=-1;
    if(!valid()){
        state=(record){.magic=0x414c0001};
        state.slots[0].minute=420;
        state.slots[1].minute=750;
        state.slots[2].minute=1320;
    }
    alarms_resync();
    for(int i=0;i<N;i++)if(state.slots[i].ringing){fired_minute[i]=state.slots[i].minute;alert_show(true);break;}
}
static void digits(char *s,unsigned minute){
    snprintf(s,8,"%02u:%02u",minute/60%24,minute%60);
}
void alarms_bookmark(void){next_edit=editing;}
void alarms_forget(void){next_edit=-1;}
static void alarm_tint(void *button,int32_t value){
    lv_obj_set_style_bg_color(button,lv_color_mix(C(0xc395ff),C(CARD),value),0);
    lv_obj_t *name=lv_obj_get_child(button,0);
    lv_color_t ink=C(value>=135?DARK:WHITE);
    if(!lv_color_eq(lv_obj_get_style_text_color(name,0),ink))
        lv_obj_set_style_text_color(name,ink,0);
}
static void update_switch(int i){
    entry *a=&state.slots[i];
    bool on=a->enabled || a->snooze;
    lv_obj_t *button=lv_obj_get_parent(rows[i].toggle);
    lv_anim_t *flight=lv_anim_get(button,alarm_tint);
    int from=flight?flight->current_value:on?0:255;
    lv_obj_set_style_text_color(rows[i].time,C(on?WHITE:GRAY),0);
    perf_label(rows[i].rule,modes[a->mode]);
    lv_obj_set_style_text_color(rows[i].rule,C(GRAY),0);
    perf_label(rows[i].toggle,on?"开启":"关闭");
    lv_obj_set_style_bg_color(button,C(on?UI_PRESSED_BRIGHT:UI_PRESSED),LV_STATE_PRESSED);
    animate_ui(button,alarm_tint,from,on?255:0,181);
}
void alarms_create(void){
    char text[16];
    editing=next_edit;next_edit=-1;
    if(editing>=0){
        ui_header("编辑闹钟");
        button(48,88,143,56,CARD,"+",HUP);
        button(219,88,143,56,CARD,"+",MUP);
        digits(text,draft.minute);
        edit_time=label(root,64,166,282,&watch_82,WHITE,text);
        button(48,248,143,56,CARD,"-",HDOWN);
        button(219,248,143,56,CARD,"-",MDOWN);
        char mode[64];
        snprintf(mode,sizeof mode,"重复    %s   >",modes[draft.mode]);
        edit_rule=button(48,318,314,55,CARD,mode,MODE);
        button(48,389,141,63,CARD,"取消",DISCARD);
        button(200,389,162,63,0xc395ff,"保存并开启",COMMIT);
        return;
    }
    ui_header("闹钟");
    for(int i=0;i<N;i++){
        entry *a=&state.slots[i];
        int y=90+i*109;
        lv_obj_t *row=ui_surface(root,25,y,249,98,25,CARD,EDIT+i,false);
        digits(text,a->minute);
        rows[i].time=left(row,22,8,204,UI_TITLE,a->enabled||a->snooze?WHITE:GRAY,text);
        rows[i].rule=left(row,23,59,206,UI_META,a->snooze?0xc395ff:GRAY,a->snooze?"稍后提醒中":modes[a->mode]);
        bool on=a->enabled||a->snooze;
        rows[i].toggle=button(284,y+14,101,70,on?0xc395ff:CARD,on?"开启":"关闭",SWITCH+i);
    }
    label(root,0,430,W,UI_META,GRAY,"点击时间编辑闹钟");
}
void alarms_action(int action){
    if(watch_current()!=ALARMS)return;
    uint64_t now=svc_local_ms();
    if(editing>=0){
        unsigned h=draft.minute/60,m=draft.minute%60;
        switch(action){
        case HUP:h=(h+1)%24;break;
        case HDOWN:h=(h+23)%24;break;
        case MUP:m=(m+1)%60;break;
        case MDOWN:m=(m+59)%60;break;
        case MODE:draft.mode=(draft.mode+1)%3;break;
        case DISCARD:pop_detail();return;
        case COMMIT:break;
        default:return;
        }
        draft.minute=h*60+m;
        if(action!=COMMIT){
            char text[64];
            if(action==MODE){
                snprintf(text,sizeof text,"重复    %s   >",modes[draft.mode]);
                change_value(edit_rule,text,1);
            }else{
                digits(text,draft.minute);
                change_value(edit_time,text,action==HUP || action==MUP?1:-1);
            }
            return;
        }
        draft.enabled=1;draft.snooze=draft.ringing=0;
        draft.due=now?after(&draft,now):0;
        state.slots[editing]=draft;
    }else if(action>=EDIT && action<EDIT+N){
        next_edit=action-EDIT;
        draft=state.slots[next_edit];
        push_detail(ALARMS);return;
    }else if(action>=SWITCH && action<SWITCH+N){
        entry *a=&state.slots[action-SWITCH];
        a->enabled=!(a->enabled || a->snooze);
        a->snooze=0;
        a->due=a->enabled && now?after(a,now):0;
    }else return;
    persist();
    alarms_resync();
    if(editing>=0)pop_detail();
    else if(!alert_active())update_switch(action-SWITCH);
}


bool alarm_summary(char *out,const char **rule){
    uint64_t best=UINT64_MAX;
    *rule="全部关闭";strcpy(out,"--:--");
    for(int i=0;i<N;i++){
        entry *a=&state.slots[i];
        if(a->ringing){digits(out,fired_minute[i]);*rule=modes[a->mode];return true;}
        uint64_t due=a->due?a->due:a->enabled?after(a,svc_local_ms()):UINT64_MAX;
        if(due<best){best=due;*rule=modes[a->mode];}
        if(a->snooze && a->snooze<best){best=a->snooze;*rule="稍后提醒";}
    }
    if(best!=UINT64_MAX)digits(out,best/60000%1440);
    return false;
}
bool alarm_answer(bool snooze){
    for(int i=0;i<N;i++)if(state.slots[i].ringing){
        state.slots[i].ringing=0;
        if(snooze)state.slots[i].snooze=svc_local_ms()+300000;
        persist();alarms_resync();return true;
    }
    return false;
}

bool alarm_edit_back(void){if(editing<0)return false;next_edit=-1;pop_detail();return true;}
