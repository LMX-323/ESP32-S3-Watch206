#include "internal.h"
#include "focus.h"

enum { STORE_FOCUS=6, RUN_PAUSE=280, RESTART, EARLIER, LATER, TODAY };
static bool running, resting;
static uint32_t left_ms;
static uint64_t anchor;
static lv_timer_t *deadline;
static lv_obj_t *digits,*phase,*meter,*primary,*hint;

static uint32_t duration(void){return resting?300000u:1500000u;}
bool focus_running(void){return running;}
bool focus_resting(void){return resting;}
uint32_t focus_remaining(void){
    uint64_t elapsed=running?svc_mono_ms()-anchor:0;
    return elapsed>=left_ms?0:left_ms-(uint32_t)elapsed;
}
static uint32_t checksum(const uint32_t *v){
    uint32_t h=2166136261u;
    for(int i=0;i<5;i++)h=(h^v[i])*16777619u;
    return h;
}
static void save_remaining(uint32_t ms){
    uint64_t wall=svc_wall_ms();
    uint32_t v[6]={0x504d0001,ms,running+2u*resting,
                   (uint32_t)wall,(uint32_t)(wall>>32)};
    v[5]=checksum(v);
    svc_write(STORE_FOCUS,v,sizeof v);
}
static void persist(void){save_remaining(left_ms);}
void focus_checkpoint(void){
    // A running record at zero means the next launch must deliver the notice.
    if(running)save_remaining(focus_remaining());
}
static void redraw(uint32_t ms){
    unsigned sec=(ms+999)/1000;
    char text[12];
    snprintf(text,sizeof text,"%02u:%02u",sec/60,sec%60);
    perf_label(digits,text);
    ring_value(meter,ms*1000u/duration());
}
static void controls(void){
    unsigned color=resting?TEAL:CORAL;
    lv_obj_set_style_arc_color(meter,C(color),LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(lv_obj_get_parent(primary),C(color),0);
    lv_obj_set_style_text_color(phase,C(color),0);
    lv_label_set_text(phase,resting?"休息":"专注");
    lv_label_set_text(hint,resting?"下一段  专注 25 分钟":"下一段  休息 5 分钟");
    lv_label_set_text(primary,running?"暂停":left_ms<duration()?"继续":resting?"开始休息":"开始专注");
}
// When hidden only the phase deadline is needed. A new phase requires a tap.
static void plan(void){
    lv_timer_pause(deadline);
    uint32_t ms=focus_remaining();
    if(running && !ms){
        running=false;resting=!resting;
        ms=left_ms=duration();
        persist();
        shell_notify(resting?NOTICE_FOCUS:NOTICE_BREAK);
        if(digits)controls();
    }
    if(digits)redraw(ms);
    if(!running)return;
    lv_timer_set_period(deadline,digits?(ms-1)%1000+1:ms);
    lv_timer_reset(deadline);
    lv_timer_resume(deadline);
}
static void tick(lv_timer_t *t){(void)t;plan();}
void focus_init(void){
    if(!deadline)deadline=lv_timer_create(tick,1000,NULL);
    running=resting=false;left_ms=duration();
    uint32_t v[6];
    if(svc_read(STORE_FOCUS,v,sizeof v)==sizeof v && v[0]==0x504d0001 &&
       v[5]==checksum(v) && v[2]<4 && (v[1] || (v[2]&1)) &&
       v[1]<=(v[2]&2?300000u:1500000u)){
        running=v[2]&1;resting=(v[2]&2)!=0;
        uint64_t then=v[3]|((uint64_t)v[4]<<32),now=svc_wall_ms();
        uint64_t elapsed=running && then && now>then?now-then:0;
        left_ms=elapsed>=v[1]?0:v[1]-(uint32_t)elapsed;
    }
    anchor=svc_mono_ms();
    if(digits)controls();
    plan();
}
void focus_create(void){
    ui_header("番茄钟");
    meter=ring(root,60,79,290,10,CORAL);
    phase=label(root,0,135,W,UI_BODY,CORAL,"");
    digits=label(root,0,224-watch_82.line_height/2,W,&watch_82,WHITE,"");
    hint=label(root,0,284,W,UI_META,GRAY,"");
    button(44,386,136,66,CARD,"重置",RESTART);
    primary=button(192,386,174,66,CORAL,"",RUN_PAUSE);
    controls();plan();
}
void focus_destroy(void){
    digits=phase=meter=primary=hint=NULL;
    plan();
}

// Gregorian day indices. The first column is Monday, Unix day zero was Thursday.
static unsigned shown, current_day;
static lv_obj_t *title,*highlight,*days[31],*month_grid;
static unsigned length(unsigned m){
    static const unsigned lengths[]={31,28,31,30,31,30,31,31,30,31,30,31};
    unsigned y=m/12;
    return lengths[m%12]+(m%12==1 && y%4==0 && (y%100!=0 || y%400==0));
}
static unsigned jan1(unsigned y){
    unsigned n=y-1;
    return 365*n+n/4-n/100+n/400-719162;
}
static unsigned civil_month(unsigned day){
    unsigned year=1970+day/366;
    while(jan1(year+1)<=day)year++;
    day-=jan1(year);
    unsigned m=year*12;
    while(day>=length(m)){day-=length(m);m++;}
    return m;
}
static unsigned today_index(void){
    uint64_t now=svc_local_ms();
    return !now || now>=253402300800000ULL?UINT32_MAX:(unsigned)(now/86400000);
}
static void draw_month(void){
    char text[32];
    if(shown)snprintf(text,sizeof text,"%04u 年 %u 月",shown/12,shown%12+1);
    else snprintf(text,sizeof text,"时间未知");
    perf_label(title,text);
    lv_obj_add_flag(highlight,LV_OBJ_FLAG_HIDDEN);
    unsigned first=jan1(shown/12);
    for(unsigned m=shown/12*12;m<shown;m++)first+=length(m);
    for(unsigned i=0;i<31;i++){
        if(!shown || i>=length(shown)){lv_obj_add_flag(days[i],LV_OBJ_FLAG_HIDDEN);continue;}
        unsigned cell=(first+3)%7+i;
        int x=52*(cell%7),y=39*(cell/7);
        bool selected=current_day==first+i;
        if(selected){
            lv_obj_set_pos(highlight,x+7,y);
            lv_obj_remove_flag(highlight,LV_OBJ_FLAG_HIDDEN);
        }
        lv_obj_remove_flag(days[i],LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_pos(days[i],x,y+(38-UI_BODY->line_height)/2);
        lv_obj_set_style_text_color(days[i],C(selected?DARK:cell%7>=5?LILAC:WHITE),0);
    }
}
void month_update(unsigned events){
    (void)events;
    unsigned day=today_index();
    if(day==current_day)return;
    if(current_day==UINT32_MAX || shown==civil_month(current_day))
        shown=day==UINT32_MAX?0:civil_month(day);
    current_day=day;
    draw_month();
}
void month_create(void){
    ui_header("月历");
    button(27,79,62,54,CARD,"<",EARLIER);
    button(321,79,62,54,CARD,">",LATER);
    title=label(root,90,106-UI_BODY->line_height/2,230,UI_BODY,LILAC,"");
    const char *week[]={"一","二","三","四","五","六","日"};
    for(int i=0;i<7;i++)label(root,23+52*i,148,52,UI_META,i>=5?LILAC:GRAY,week[i]);
    month_grid=box(root,23,183,364,234,0,0);
    lv_obj_set_style_bg_opa(month_grid,LV_OPA_TRANSP,0);
    highlight=box(month_grid,0,0,38,38,19,LILAC);
    for(unsigned i=0;i<31;i++){
        char text[4];snprintf(text,sizeof text,"%u",i+1);
        days[i]=label(month_grid,0,0,52,UI_BODY,WHITE,text);
    }
    button(126,423,158,52,CARD,"回到本月",TODAY);
    current_day=today_index();
    shown=current_day==UINT32_MAX?0:civil_month(current_day);
    draw_month();
}
static void glide_month(void *o,int32_t offset){
    perf_num(o,LV_STYLE_TRANSLATE_X,offset);
    perf_num(o,LV_STYLE_OPA,255-7*LV_ABS(offset));
}
void focus_action(int action){
    if(watch_asleep())return;
    if(watch_current()==MONTH_VIEW){
        unsigned prior=shown;
        if(action==EARLIER && shown>1970*12)shown--;
        else if(action==LATER && shown && shown<10000*12-1)shown++;
        else if(action==TODAY){
            current_day=today_index();
            shown=current_day==UINT32_MAX?0:civil_month(current_day);
        }else return;
        draw_month();
        if(prior!=shown && !system_saver()){
            int direction=shown>prior?1:-1;
            animate_ui(month_grid,glide_month,direction*22,0,196);
            animate_ui(title,glide_month,direction*14,0,162);
        }
    }else if(watch_current()==POMODORO){
        if(action==RESTART){
            running=resting=false;left_ms=duration();
        }else if(action==RUN_PAUSE){
            left_ms=focus_remaining();
            if(!left_ms){plan();return;}
            anchor=svc_mono_ms();
            running=!running;
        }else return;
        persist();controls();plan();
    }
}
