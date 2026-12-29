#include "internal.h"
#include "chrono.h"
#include "services.h"

enum { STORE_CHRONO=4, LIMIT_MS=359999999, START_STOP=210, LAP_RESET };
static uint32_t elapsed, count, splits[4];
static uint64_t anchor;
static bool active;
static lv_timer_t *refresh;
static lv_obj_t *digits,*fraction,*rows[3][3],*primary,*secondary;
static uint32_t drawn_second;

static uint32_t elapsed_at(uint64_t now){
    uint64_t delta=active?now-anchor:0;
    return delta>=LIMIT_MS-elapsed?LIMIT_MS:elapsed+(uint32_t)delta;
}
uint32_t chrono_elapsed(void){return elapsed_at(svc_mono_ms());}
unsigned chrono_laps(void){return count;}
bool chrono_running(void){return active && chrono_elapsed()<LIMIT_MS;}

static uint32_t checksum(const uint32_t *v){
    uint32_t sum=2166136261u;
    for(int i=0;i<9;i++)sum=(sum^v[i])*16777619u;
    return sum;
}
// Four cumulative boundaries preserve three complete lap durations.
static void persist(void){
    uint64_t wall=svc_wall_ms();
    uint32_t v[10]={0x53570001,elapsed,count|(active?0x80000000u:0),
        (uint32_t)wall,(uint32_t)(wall>>32)};
    memcpy(v+5,splits,sizeof splits);
    v[9]=checksum(v);
    svc_write(STORE_CHRONO,v,sizeof v);
}
// Settle the live interval before taking a fresh wall-clock anchor for restart.
void chrono_checkpoint(void){
    if(!active)return;
    uint64_t now=svc_mono_ms();
    elapsed=elapsed_at(now);
    anchor=now;
    if(elapsed==LIMIT_MS)active=false;
    persist();
}
void chrono_init(void){
    uint32_t v[10];
    active=false;elapsed=count=0;
    memset(splits,0,sizeof splits);
    if(svc_read(STORE_CHRONO,v,sizeof v)!=sizeof v || v[0]!=0x53570001 ||
       v[1]>LIMIT_MS || v[9]!=checksum(v))return;
    unsigned n=v[2]&0x7fffffff;
    if(n>v[1])return;
    for(unsigned i=0;i<4;i++){
        if(i>=n){if(v[5+i])return;}
        else if(!v[5+i] || v[5+i]>v[1] || (i && v[5+i]>=v[4+i]))return;
    }
    count=n;memcpy(splits,v+5,sizeof splits);
    uint64_t now=svc_wall_ms(),then=v[3]|((uint64_t)v[4]<<32);
    active=v[2]>>31;
    uint64_t delta=active && then && now>then?now-then:0;
    elapsed=delta>=LIMIT_MS-v[1]?LIMIT_MS:v[1]+(uint32_t)delta;
    anchor=svc_mono_ms();
    if(elapsed==LIMIT_MS)active=false;
}
static void format_time(char *buf,size_t len,uint32_t ms){
    snprintf(buf,len,"%02u:%02u:%02u.%02u",(unsigned)(ms/3600000),
        (unsigned)(ms/60000%60),(unsigned)(ms/1000%60),(unsigned)(ms/10%100));
}
static void draw_time(void){
    uint32_t ms=chrono_elapsed();
    // The font uses tabular figures. Only the final two cells change
    // between seconds, even while the previous lap animates underneath.
    if(ms/1000!=drawn_second){
        char text[24];format_time(text,sizeof text,ms);text[9]=0;
        perf_label(digits,text);
        drawn_second=ms/1000;
    }
    char tail[]={(char)('0'+ms/100%10),(char)('0'+ms/10%10),0};
    perf_label(fraction,tail);
}
static void redraw(void){
    draw_time();
    lv_label_set_text(primary,active?"暂停":elapsed==LIMIT_MS?"重置":elapsed?"继续":"开始");
    lv_label_set_text(secondary,active?"分段":"重置");
    for(unsigned i=0;i<3;i++){
        char text[16]="",lap[24]="",total[24]="";
        if(i<count){
            format_time(lap,sizeof lap,splits[i]-splits[i+1]);
            format_time(total,sizeof total,splits[i]);
            snprintf(text,sizeof text,"%02u",(unsigned)(count-i));
        }
        perf_label(rows[i][0],text);
        perf_label(rows[i][1],lap);
        perf_label(rows[i][2],total);
    }
    if(active)lv_timer_resume(refresh);
    else lv_timer_pause(refresh);
}
static void tick(lv_timer_t *t){
    (void)t;
    if(!chrono_running()){
        elapsed=LIMIT_MS;active=false;persist();redraw();
    }else draw_time();
}
void chrono_create(void){
    ui_header("秒表");
    drawn_second=UINT32_MAX;
    lv_point_t size,tail;
    lv_text_get_size(&size,"00:00:00.00",&watch_34,0,0,W,LV_TEXT_FLAG_NONE);
    lv_text_get_size(&tail,"00",&watch_34,0,0,W,LV_TEXT_FLAG_NONE);
    int start=(W-size.x)/2;
    digits=label(root,start,102,size.x-tail.x,&watch_34,TEAL,"");
    fraction=label(root,start+size.x-tail.x,102,tail.x,&watch_34,TEAL,"");
    const char *titles[]={"最近三段","分段用时","累计用时"};
    int x[]={28,116,248},width[]={88,132,132};
    lv_obj_t *laps=box(root,24,207,362,152,26,CARD);
    for(int col=0;col<3;col++){
        label(root,x[col],176,width[col],&watch_17,GRAY,titles[col]);
        for(int i=0;i<3;i++)
            rows[i][col]=label(laps,x[col]-24,16+46*i,width[col],&watch_17,i?WHITE:TEAL,"");
    }
    secondary=button(44,386,149,66,CARD,"重置",LAP_RESET);
    primary=button(208,386,158,66,TEAL,"开始",START_STOP);
    refresh=lv_timer_create(tick,system_saver()?1000:100,NULL);
    if(!chrono_running()){elapsed=chrono_elapsed();active=false;}
    redraw();
}
static void lap_arrive(void *o,int32_t rise){
    perf_num(o,LV_STYLE_TRANSLATE_Y,-rise);
    perf_num(o,LV_STYLE_TEXT_OPA,255-rise*11);
}
void chrono_destroy(void){
    lv_timer_delete(refresh);refresh=NULL;
}
void chrono_action(int action){
    if(watch_current()==TIMER && action>=200 && action<=205 && !watch_running()){
        static const int change[]={3600,60,1,-3600,-60,-1};
        int seconds=(int)watch_timer_duration()+change[action-200];
        watch_timer_set(seconds<1?1:seconds>86399?86399:seconds);
        return;
    }
    if(!refresh || (action!=START_STOP && action!=LAP_RESET))return;
    uint64_t now=svc_mono_ms();
    elapsed=elapsed_at(now);anchor=now;
    if(action==START_STOP && elapsed<LIMIT_MS)active=!active;
    else if(action==LAP_RESET && active && elapsed<LIMIT_MS){
        if(elapsed>splits[0]){
            memmove(splits+1,splits,3*sizeof *splits);
            splits[0]=elapsed;count++;
            if(!system_saver())for(int i=0;i<3;i++)
                animate_ui(rows[0][i],lap_arrive,12,0,168+16*i);
        }
    }else{
        active=false;elapsed=count=0;
        memset(splits,0,sizeof splits);
    }
    persist();redraw();
}
