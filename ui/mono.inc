enum { MONO_TIME=56, MONO_BLANK, MONO_OPEN };
static unsigned hidden_at;
static struct {
    lv_obj_t *time_area,*stack,*front,*weather;
    char drawn_weather[20];
    unsigned arrival,pressed_at,featured,pressed_id;
    int progress;
    bool expanded;
} glance;
static int sky,degrees;
static bool valid_weather;
static void mono_weather_drawn(lv_event_t *e){
    const char *text=lv_label_get_text(lv_event_get_target(e));
    snprintf(glance.drawn_weather,sizeof glance.drawn_weather,"%s",text);
}
const char *watch_weather_drawn(void){
    return glance.drawn_weather[0]?glance.drawn_weather:"pending";
}
static void mono_weather(void){
    if(!glance.weather)glance.weather=box(root,209,405,181,68,0,0);
    lv_obj_clean(glance.weather);
    static const int icons[]={TEMP,SUN,CLOUD,RAIN};
    static const int offset[]={-1,0,2,-2};
    glyph(glance.weather,48,17+offset[sky],icons[sky],0xb5bfc7);
    char t[20]="--°C";
    if(valid_weather)snprintf(t,sizeof t,"%d°C",degrees);
    lv_obj_t *value=label(glance.weather,82,0,86,&metric_28,0xe6ebf0,"");
    mono_metric(value,t,86);
    glance.drawn_weather[0]=0;
    lv_obj_add_event_cb(value,mono_weather_drawn,LV_EVENT_DRAW_POST,NULL);
}
#ifdef WATCH206_MQTT
#include "mq_view.h"
static int local_condition,local_celsius;
static bool local_valid,mq_valid;
void mq_weather(int condition,int celsius,bool valid){
    if(mq_valid==valid && (!valid || (condition==sky && celsius==degrees)))return;
    mq_valid=valid;
    if(!valid){watch_weather(local_condition,local_celsius,local_valid);return;}
    valid_weather=true;sky=condition;degrees=celsius;
    if(glance.weather)mono_weather();
}
#endif
void watch_weather(int condition,int celsius,bool valid){
#ifdef WATCH206_MQTT
    local_condition=condition;local_celsius=celsius;local_valid=valid;
    if(mq_valid)return;
    if(!valid)sky=0;
#endif
    valid_weather=valid && condition>=1 && condition<=3;
    if(valid_weather){sky=condition;degrees=celsius;}
    if(glance.weather)mono_weather();
}
static void mono_position(void *obj,int32_t p){
    glance.progress=p;
    lv_obj_set_y(obj,148-102*p/1000);
    lv_obj_set_y(glance.stack,341-85*p/1000);
    lv_obj_set_height(glance.stack,LV_MIN(128,52+85*p/1000));
    perf_num(glance.stack,LV_STYLE_OPA,p*255/1000);
    lv_obj_set_flag(glance.stack,LV_OBJ_FLAG_HIDDEN,p==0);
}
static void drop(void *obj,int32_t p){
    lv_obj_set_y(obj,p-24);
    perf_num(obj,LV_STYLE_OPA,255*p/24);
}
static void sink(void *o,int32_t p){
    lv_obj_set_y(o,p*9/1000);
    perf_scale(o,256-16*p/1000);
    perf_num(o,LV_STYLE_OPA,255-p*255/1000);
}
static void summary_down(lv_event_t *e){(void)e;glance.pressed_id=glance.featured;}
static void mono_refresh(bool animate){
    const char *source,*title,*detail;
    const notice *n=shell_summary(&source,&title,&detail);
    unsigned arrival=notice_arrival();
    bool added=animate && glance.expanded && arrival!=glance.arrival;
    glance.arrival=arrival;
    glance.featured=n?n->id:0;
    lv_obj_t *last=added && n?glance.front:NULL;
    if(last)lv_obj_set_parent(last,root);
    lv_obj_clean(glance.stack);
    glance.front=NULL;
    if(!n || hidden_at==arrival){
        glance.expanded=false;
        lv_anim_delete(glance.time_area,mono_position);
        mono_position(glance.time_area,0);
        return;
    }
    if(system_unread()>2)box(glance.stack,24,18,322,108,16,0x111519);
    if(system_unread()>1)box(glance.stack,12,9,346,108,16,0x171c21);
    if(last){
        lv_obj_set_parent(last,glance.stack);lv_obj_remove_flag(last,LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_pos(last,0,0);lv_anim_delete(last,drop);
        lv_obj_set_style_transform_pivot_x(last,185,0);
        animate_ui(last,sink,0,1000,320);
        lv_obj_delete_delayed(last,330);
    }
    glance.front=notice_card(glance.stack,n,0,MONO_OPEN,false);
    lv_obj_add_event_cb(glance.front,summary_down,LV_EVENT_PRESSED,NULL);
    if(added)animate_ui(glance.front,drop,0,24,320);
    if(!glance.expanded && animate)animate_ui(glance.time_area,mono_position,glance.progress,1000,320);
    else if(!animate)mono_position(glance.time_area,1000);
    glance.expanded=true;
}
void face_notices_changed(void){if(glance.time_area)mono_refresh(true);}
static void mono_pressed(lv_event_t *e){(void)e;glance.pressed_at=notice_arrival();}
static void mono_toggle(void){
    if(!glance.expanded || glance.pressed_at!=notice_arrival())return;
    hidden_at=notice_arrival();
    glance.expanded=false;
    animate_ui(glance.time_area,mono_position,glance.progress,0,320);
}
static void mono_destroy(void){memset(&glance,0,sizeof glance);}
static void mono(void){
    glance.time_area=box(root,0,148,W,164,0,0);
    tap(glance.time_area,MONO_TIME);
    lv_obj_add_event_cb(glance.time_area,mono_pressed,LV_EVENT_PRESSED,NULL);
    lv_obj_set_style_bg_color(glance.time_area,C(0),LV_STATE_PRESSED);
    date=label(glance.time_area,0,5,W,UI_BODY,0xc2c9d0,"");
    clocktext=label(glance.time_area,0,55,W,&dial_126,WHITE,"");
    lv_obj_set_style_text_letter_space(clocktext,4,0);
    glance.stack=box(root,20,256,370,128,0,0);
    lv_obj_add_flag(glance.stack,LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_set_style_bg_opa(glance.stack,0,0);
    mono_refresh(false);
}
static void mono_preview(lv_obj_t *p){
    label(p,5,39,194,UI_META,GRAY,"12月24日   周四");
    lv_obj_t *time=label(p,5,73,194,&dial_48,WHITE,"10:28");
    lv_obj_set_style_text_letter_space(time,2,0);
    lv_obj_t *card=box(p,12,127,180,48,15,0x202a30);
    label(card,0,14,180,UI_META,color_for(candidate,draft_style),"通知");
}

int mono_clock_y(void){return glance.time_area?203-102*glance.progress/1000:203;}
void mono_clock_hidden(bool hidden){
    if(glance.time_area)lv_obj_set_flag(clocktext,LV_OBJ_FLAG_HIDDEN,hidden);
}
