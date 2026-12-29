#include "internal.h"
#include "chrono.h"
#include "alarms.h"
#include "focus.h"

static void hold(lv_event_t *e){
    (void)e;
    if(!gesture_cancelled()&&watch_current()==HOME){
        lv_indev_wait_release(lv_indev_active());
        request(PICKER);
    }
}
lv_obj_t *box(lv_obj_t *parent,int x,int y,int w,int h,int radius,unsigned color){
    lv_obj_t *o=lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_pos(o,x,y);lv_obj_set_size(o,w,h);
    lv_obj_set_style_bg_color(o,C(color),0);
    lv_obj_set_style_bg_opa(o,LV_OPA_COVER,0);
    lv_obj_set_style_radius(o,radius,0);
    lv_obj_remove_flag(o,LV_OBJ_FLAG_SCROLLABLE|LV_OBJ_FLAG_CLICKABLE);
    return o;
}
lv_obj_t *label(lv_obj_t *parent,int x,int y,int w,const lv_font_t *font,unsigned color,const char *str){
    lv_obj_t *o=lv_label_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_style_text_font(o,font,0);
    lv_obj_set_style_text_color(o,C(color),0);
    lv_obj_set_style_text_align(o,LV_TEXT_ALIGN_CENTER,0);
    lv_obj_set_width(o,w);lv_obj_set_height(o,LV_SIZE_CONTENT);
    lv_label_set_long_mode(o,LV_LABEL_LONG_CLIP);
    lv_label_set_text(o,str);
    lv_obj_set_pos(o,x,y);
    return o;
}
// Overlay controls do not always bubble to the page gesture handler.
// Keep their click cancellation local to the current pointer contact.
static lv_point_t overlay_start;
static bool overlay_drag;
static void overlay_motion(lv_event_t *e){
    lv_indev_t *input=lv_indev_active();
    if(!input)return;
    lv_point_t p;lv_indev_get_point(input,&p);
    if(lv_event_get_code(e)==LV_EVENT_PRESSED){
        overlay_start=p;overlay_drag=false;
    }else if(LV_MAX(LV_ABS(p.x-overlay_start.x),LV_ABS(p.y-overlay_start.y))>=12)
        overlay_drag=true;
}
static bool overlay_action(int action){
    return action==BANNER || action==ALERT_OK || action==ALERT_END;
}
static void click(lv_event_t *e){
    int action=(int)(intptr_t)lv_event_get_user_data(e);
    if(overlay_action(action)){
        overlay_motion(e);
        if(!overlay_drag)request(action);
    }else if(!gesture_cancelled())request(action);
}
void tap(lv_obj_t *o,int action){
    lv_obj_add_flag(o,LV_OBJ_FLAG_CLICKABLE|LV_OBJ_FLAG_EVENT_BUBBLE|LV_OBJ_FLAG_PRESS_LOCK);
    if(overlay_action(action)){
        lv_obj_add_event_cb(o,overlay_motion,LV_EVENT_PRESSED,NULL);
        lv_obj_add_event_cb(o,overlay_motion,LV_EVENT_PRESSING,NULL);
    }else lv_obj_add_event_cb(o,hold,LV_EVENT_LONG_PRESSED,NULL);
    lv_obj_add_event_cb(o,click,LV_EVENT_SHORT_CLICKED,(void*)(intptr_t)action);
    lv_obj_set_style_bg_color(o,C(0x586278),LV_STATE_PRESSED);
}
lv_obj_t *button(int x,int y,int w,int h,unsigned col,const char *text,int action){
    lv_obj_t *b=ui_surface(root,x,y,w,h,h/2,col,action,col!=PANEL);

    return label(b,0,(h-watch_22.line_height)/2,w,&watch_22,col==CARD?WHITE:DARK,text);
}
lv_obj_t *ring(lv_obj_t *parent,int x,int y,int d,int width,unsigned color){
    lv_obj_t *o=lv_arc_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o,d,d);lv_obj_set_pos(o,x,y);
    lv_obj_remove_flag(o,LV_OBJ_FLAG_CLICKABLE|LV_OBJ_FLAG_SCROLLABLE);
    lv_arc_set_bg_angles(o,0,360);lv_arc_set_rotation(o,270);
    lv_arc_set_range(o,0,1000);
    lv_obj_set_style_arc_color(o,C(0x303740),0);
    lv_obj_set_style_arc_color(o,C(color),LV_PART_INDICATOR);
    lv_obj_set_style_arc_width(o,width,0);
    lv_obj_set_style_arc_width(o,width,LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(o,true,LV_PART_INDICATOR);
    return o;
}

lv_obj_t *left(lv_obj_t *p,int x,int y,int w,const lv_font_t *f,unsigned c,const char *s){
    lv_obj_t *o=label(p,x,y,w,f,c,s);
    lv_obj_set_style_text_align(o,LV_TEXT_ALIGN_LEFT,0);
    return o;
}
void format_steps(char *buf,size_t size){
    if(!data.goal && !data.demo){snprintf(buf,size,"--");return;}
    if(data.steps>=1000) snprintf(buf,size,"%u,%03u",data.steps/1000,data.steps%1000);
    else snprintf(buf,size,"%u",data.steps);
}
static lv_obj_t *timer_reset,*meter,*timer_value[3],*adjust[6],*timer_title,*start_label,*steps_label,*quota_label,*state_label;
static void detail(const char *title,unsigned col){
    (void)col;ui_header(title);
}
static void activity(void){
    detail("今日活动",0x59e89f);
    meter=ring(root,53,92,304,20,0x59e89f);
    steps_label=label(root,55,195,300,&watch_34,WHITE,"");
    quota_label=label(root,55,248,300,&watch_22,GRAY,"");
    state_label=label(root,26,424,358,&watch_22,0x59e89f,"");
}
static lv_obj_t *live_digits,*units[3];
static bool was_counting;
void timer_digits(lv_obj_t *o,unsigned sec){
    bool hours=watch_timer_duration()>=3600;
    lv_obj_set_style_text_font(o,hours?&dial_48:&watch_82,0);
    if(hours)lv_label_set_text_fmt(o,"%02u:%02u:%02u",sec/3600,sec/60%60,sec%60);
    else lv_label_set_text_fmt(o,"%02u:%02u",sec/60,sec%60);
}
void timer_digits_visible(bool show){lv_obj_set_flag(live_digits,LV_OBJ_FLAG_HIDDEN,!show);}
static void action_fade(void *o,int32_t opacity){lv_obj_set_style_opa(o,opacity,0);}
static void timer_view(void){
    was_counting=false;
    live_digits=label(root,0,138,W,&watch_82,WHITE,"");
    lv_obj_set_style_transform_pivot_x(live_digits,W/2,0);
    lv_obj_set_style_transform_pivot_y(live_digits,30,0);
    lv_obj_set_style_transform_scale(live_digits,300,0);
    ui_header("计时器");
    static const char *unit[]={"时","分","秒"};
    timer_title=label(root,24,84,362,&watch_17,0xff994e,"");
    for(int i=0;i<3;i++){
        int x=44+110*i;
        adjust[i]=lv_obj_get_parent(button(x,116,102,50,CARD,"+",200+i));
        timer_value[i]=label(root,x,173,102,&watch_34,WHITE,"");
        units[i]=label(root,x,221,102,&watch_17,GRAY,unit[i]);
        adjust[i+3]=lv_obj_get_parent(button(x,255,102,50,CARD,"-",203+i));
    }
    box(root,44,338,322,10,5,UI_TRACK);
    meter=box(root,44,338,322,10,5,0xff994e);
    timer_reset=button(44,386,149,66,CARD,"重置",RESET);
    start_label=button(208,386,158,66,0xff994e,"开始",TOGGLE);
}
static lv_obj_t *task_id,*task_title,*reset_label;
static void codex(void){
#ifdef WATCH206_MQTT
    if(!data.demo){mq_codex_create();return;}
#endif
    detail("Codex",0x55baff);
    lv_obj_t *a=box(root,22,93,366,132,32,0x152330);
    task_id=left(a,25,17,147,&watch_17,SKY,"");
    left(a,169,17,185,&watch_17,GRAY,"离线演示  /  只读");
    task_title=left(a,25,51,311,&watch_22,WHITE,"");
    state_label=left(a,25,91,311,&watch_17,SKY,"");
    lv_obj_t *b=box(root,22,237,366,125,32,CARD);
    left(b,25,21,210,&watch_17,GRAY,"主窗口剩余额度");
    quota_label=label(b,211,11,133,&watch_34,WHITE,"");
    box(b,26,62,308,10,5,0x333b46);
    meter=box(b,26,62,1,10,5,0x55baff);
    reset_label=left(b,25,86,311,&watch_17,GRAY,"");
    button(40,382,157,66,CARD,"上一项",TASK_PREV);
    button(213,382,157,66,CARD,"下一项",TASK_NEXT);
}
static void activity_update(unsigned changed){
    (void)changed;
    char buf[48];
    format_steps(buf,sizeof buf);
    lv_label_set_text(steps_label,buf);
    unsigned pct=data.goal?(unsigned)((uint64_t)data.steps*100/data.goal):0;
    lv_arc_set_value(meter,pct>=100?1000:pct*10);
    if(!data.goal && !data.demo){
        lv_label_set_text(quota_label,"暂无数据");
        lv_label_set_text(state_label,"");return;
    }
    snprintf(buf,sizeof(buf),"目标  %u",data.goal);lv_label_set_text(quota_label,buf);
    snprintf(buf,sizeof(buf),"今日已完成  %u%%",pct);lv_label_set_text(state_label,buf);
}
static void timer_update(unsigned changed){
    (void)changed;
    unsigned sec=watch_seconds(),duration=watch_timer_duration();
    bool running=watch_running();
    bool editing=!running && sec==duration;
    timer_digits_visible(!editing);
    if(!editing)timer_digits(live_digits,sec);
    if(was_counting && !sec){
        animate_ui(lv_obj_get_parent(start_label),action_fade,65,255,300);
        animate_ui(lv_obj_get_parent(timer_reset),action_fade,65,255,300);
    }
    was_counting=running;
    unsigned values[]={sec/3600,sec/60%60,sec%60};
    char text[64];
    for(int i=0;i<3;i++){
        snprintf(text,sizeof text,"%02u",values[i]);
        lv_obj_set_flag(timer_value[i],LV_OBJ_FLAG_HIDDEN,!editing);
        lv_obj_set_flag(units[i],LV_OBJ_FLAG_HIDDEN,!editing);
        lv_label_set_text(timer_value[i],text);
    }
    for(int i=0;i<6;i++)lv_obj_set_flag(adjust[i],LV_OBJ_FLAG_HIDDEN,!editing);
    lv_obj_set_width(meter,sec*322/duration);
    snprintf(text,sizeof text,"%s    %02u:%02u:%02u",
        running?"进行中":!sec?"已结束":sec==duration?"倒计时":"已暂停",
        duration/3600,duration/60%60,duration%60);
    lv_label_set_text(timer_title,text);
    lv_label_set_text(timer_reset,sec?"重置":"关闭");
    lv_label_set_text(start_label,running?"暂停":!sec?"再来一次":sec==duration?"开始":"继续");
}
static void codex_update(unsigned changed){
#ifdef WATCH206_MQTT
    if(!data.demo){mq_codex_update();return;}
#endif
    (void)changed;
    char buf[24];
    lv_label_set_text_fmt(task_id,"任务  %02u / %02u",bridge_index()+1,(unsigned)BR_TASKS);
    lv_label_set_text(task_title,bridge_title());
    lv_label_set_text(state_label,bridge_status(false));
    unsigned state=bridge_state();
    lv_obj_set_style_text_color(state_label,C(state==BR_FAILED?0xff994e:state==BR_DONE?MINT:SKY),0);
    uint64_t reset=bridge_reset();
    if(reset)lv_label_set_text_fmt(reset_label,"重置  %02u:%02u UTC",(unsigned)(reset/3600%24),(unsigned)(reset/60%60));
    else lv_label_set_text(reset_label,"重置  未知");
    if(data.quota<0) strcpy(buf,"--");else snprintf(buf,sizeof buf,"%d%%",data.quota);
    lv_label_set_text(quota_label,buf);
    lv_obj_set_width(meter,data.quota<0?0:308*data.quota/100);
}
static void energy(void){
    detail("电量",0x76ebcb);
    meter=ring(root,61,96,288,17,0x76ebcb);
    quota_label=label(root,69,213,272,&watch_34,WHITE,"");
    label(root,0,420,W,&watch_17,GRAY,data.demo?"模拟数据":"");
}
static void energy_update(unsigned changed){
    (void)changed;
    char buf[20];
    if(data.battery>100)strcpy(buf,"--");
    else snprintf(buf,sizeof buf,"%u%%",data.battery);
    lv_label_set_text(quota_label,buf);
    lv_arc_set_value(meter,data.battery<=100?data.battery*10:0);
}
const app registry[PAGE_COUNT]={
#ifdef WATCH206_MUSIC
    [TRANSFER] = {"无线传输",SKY,0,transfer_create,NULL,NULL,transfer_destroy,true},
    [MUSIC] = {"音乐",TEAL,0,music_create,NULL,NULL,music_destroy,true},
#endif
    [STOPWATCH] = {"秒表",TEAL,0,chrono_create,NULL,NULL,chrono_destroy,true},
    [ALARMS] = {"闹钟",0xc395ff,0,alarms_create,NULL,NULL,NULL,true},
    [POMODORO] = {"番茄钟",0xff994e,0,focus_create,NULL,NULL,focus_destroy,true},
    [MONTH_VIEW] = {"月历",LILAC,MINUTE,month_create,month_update,NULL,NULL,true},
    [HOME]     = {"表盘",WHITE,0,face_create,face_update,NULL,face_destroy,false},
    [ACTIVITY] = {"今日活动",0x59e89f,STEPS,activity,activity_update,NULL,NULL,true},
    [TIMER]    = {"计时器",0xff994e,COUNTDOWN,timer_view,timer_update,NULL,NULL,true},
    [CODEX]    = {"Codex",SKY,TASK,codex,codex_update,NULL,NULL,true},
    [LAUNCHER] = {"应用",WHITE,0,deck_create,NULL,NULL,NULL,false},
    [PICKER]   = {"表盘管理",0xd2b9ff,0,picker_create,NULL,NULL,NULL,true},
    [EDITOR]   = {"编辑组件",WHITE,0,editor_create,NULL,NULL,NULL,false},
    [ENERGY]   = {"电量",0x76ebcb,POWER,energy,energy_update,NULL,NULL,false},
    [CONTROL]  = {"控制中心",SKY,0,shell_mount,NULL,NULL,NULL,true},
    [CARDS]    = {"功能卡片",MINT,0,shell_mount,shell_update,NULL,NULL,false},
    [INBOX]    = {"通知中心",0xffc080,0,shell_mount,NULL,NULL,NULL,true},
    [SETTINGS] = {"设置",0xd2b9ff,0,shell_mount,NULL,NULL,NULL,true},
    [MESSAGE]  = {"通知详情",WHITE,0,shell_mount,NULL,NULL,NULL,false},
    [CONFIRM]  = {"清除",0xff994e,0,shell_mount,NULL,NULL,NULL,false}
};
