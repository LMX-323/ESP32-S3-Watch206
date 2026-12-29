enum { MONO_TIME=56, MONO_BLANK, MONO_OPEN };
static unsigned hidden_at;
static struct {
    lv_obj_t *time_area,*stack,*slot,*front,*past,*back[2],*weather;
    char drawn_weather[20];
    unsigned arrival,pressed_at,featured,pressed_id,past_id;
    unsigned cached_minute;
    int progress;
    bool expanded,cached_clock;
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
    if(!glance.weather){
        glance.weather=box(root,209,405,181,68,0,0);
        lv_obj_set_style_bg_opa(glance.weather,LV_OPA_TRANSP,0);
        lv_obj_add_flag(glance.weather,UI_SPARSE);
    }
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
    // Give the clock a small lead, then reveal the unscaled card from a
    // fixed baseline. The stack needs no alpha layer or transformed bitmap.
    int h=(128*(p-p*(1000-p)/5000)+500)/1000;
    lv_obj_set_y(glance.stack,384-h);
    lv_obj_set_height(glance.stack,h);
    lv_obj_set_flag(glance.stack,LV_OBJ_FLAG_HIDDEN,p==0);
}
enum { NOTICE_PITCH=116 };
static void feed_card(void *o,int32_t y){
    lv_obj_set_y(o,y);
    if(glance.past)lv_obj_set_y(glance.past,y+NOTICE_PITCH);
    for(int i=0;i<2;i++)lv_obj_set_y(glance.back[i],86+(i+1)*9*y/NOTICE_PITCH);
}
static void finish_feed(lv_anim_t *a){
    (void)a;
    if(glance.past)lv_obj_delete(glance.past);
    glance.past=NULL;glance.past_id=0;
}
static void summary_down(lv_event_t *e){(void)e;glance.pressed_id=glance.featured;}
static void mono_refresh(bool animate){
    const char *source,*title,*detail;
    const notice *n=shell_summary(&source,&title,&detail);
    unsigned arrival=notice_arrival();
    bool added=animate && glance.expanded && arrival!=glance.arrival &&
               glance.progress>=800 && notices_find(glance.featured);
    glance.arrival=arrival;
    if(!n || hidden_at==arrival){
        // Locking or withdrawing a notification removes its text immediately.
        lv_obj_clean(glance.stack);
        glance.slot=glance.front=glance.past=NULL;glance.featured=glance.past_id=0;
        glance.expanded=false;
        lv_anim_delete(glance.time_area,mono_position);
        mono_position(glance.time_area,0);
        return;
    }
    if(!glance.slot){
        // Only the lower lips are exposed below the front card.
        glance.back[1]=box(glance.stack,24,86,322,40,16,0x111519);
        glance.back[0]=box(glance.stack,12,86,346,31,16,0x171c21);
        glance.slot=box(glance.stack,0,0,370,108,0,0);
        lv_obj_add_flag(glance.slot,LV_OBJ_FLAG_EVENT_BUBBLE);
        lv_obj_set_style_bg_opa(glance.slot,LV_OPA_TRANSP,0);
    }
    unsigned unread=system_unread();
    for(unsigned i=0;i<2;i++)lv_obj_set_flag(glance.back[i],LV_OBJ_FLAG_HIDDEN,unread<i+2);
    int y=-NOTICE_PITCH;
    if(glance.front){
        lv_anim_delete(glance.front,feed_card);
        if(added && !glance.past){
            glance.past=glance.front;glance.past_id=glance.featured;
            lv_obj_remove_flag(glance.past,LV_OBJ_FLAG_CLICKABLE);
        }else{
            // Coalesce bursts at the current position. Never keep more than
            // the outgoing and incoming cards, or delay a privacy change.
            if(added && notices_find(glance.past_id))y=lv_obj_get_style_y(glance.front,0);
            else finish_feed(NULL);
            lv_obj_delete(glance.front);
        }
    }
    glance.featured=n->id;
    glance.front=notice_card(glance.slot,n,0,MONO_OPEN,false);
    lv_obj_add_event_cb(glance.front,summary_down,LV_EVENT_PRESSED,NULL);
    if(glance.past && y<0)animate_from(glance.front,feed_card,y,0,114-y,-y,finish_feed);
    else {finish_feed(NULL);feed_card(glance.front,0);}
    if(!glance.expanded && animate)animate_ui(glance.time_area,mono_position,glance.progress,1000,292);
    else if(!animate)mono_position(glance.time_area,1000);
    glance.expanded=true;
}
void face_notices_changed(bool animate){
    if(!glance.time_area)return;
    if(!animate)lv_anim_delete(glance.time_area,mono_position);
    mono_refresh(animate);
}
static void mono_pressed(lv_event_t *e){(void)e;glance.pressed_at=notice_arrival();}
static void mono_toggle(void){
    if(!glance.expanded || glance.pressed_at!=notice_arrival())return;
    hidden_at=notice_arrival();
    glance.expanded=false;
    animate_ui(glance.time_area,mono_position,glance.progress,0,246);
}
static void mono_destroy(void){memset(&glance,0,sizeof glance);}
// Four tabular 81 px advances plus a 34 px colon, with a pixel to spare
// on each side. The 360 x 97 cache only belongs to this mounted Mono face.
enum { MONO_CLOCK_WIDTH=360 };
#if LV_USE_CANVAS
static void render_clock(lv_event_t *e){
    lv_obj_t *o=lv_event_get_target_obj(e);
    char text[32];snprintf(text,sizeof text,"%02d:%02d",data.hour,data.minute);
    lv_canvas_fill_bg(o,C(0),LV_OPA_COVER);
    lv_layer_t layer;lv_canvas_init_layer(o,&layer);
    lv_draw_label_dsc_t d;lv_draw_label_dsc_init(&d);
    d.text=text;d.font=&dial_126;d.color=C(WHITE);d.align=LV_TEXT_ALIGN_CENTER;
    lv_area_t area={0,0,MONO_CLOCK_WIDTH-1,dial_126.line_height-1};
    lv_draw_label(&layer,&d,&area);
    lv_canvas_finish_layer(o,&layer);
}
#endif
static void mono_time(const char *text){
#if LV_USE_CANVAS
    if(glance.cached_clock){
        unsigned key=(unsigned)(data.hour*60+data.minute)+1;
        if(glance.cached_minute && key!=glance.cached_minute)face_canvas_refresh(clocktext);
        glance.cached_minute=key;
        return;
    }
#endif
    perf_label(clocktext,text);
}
static void mono(void){
    glance.time_area=box(root,0,148,W,164,0,0);
    lv_obj_set_style_bg_opa(glance.time_area,LV_OPA_TRANSP,0);
    lv_obj_add_flag(glance.time_area,UI_SPARSE);
    tap(glance.time_area,MONO_TIME);
    lv_obj_add_event_cb(glance.time_area,mono_pressed,LV_EVENT_PRESSED,NULL);
    date=label(glance.time_area,85,5,240,UI_BODY,0xc2c9d0,"");
    clocktext=NULL;
#if LV_USE_CANVAS
    clocktext=face_canvas(glance.time_area,(W-MONO_CLOCK_WIDTH)/2,55,MONO_CLOCK_WIDTH,dial_126.line_height,render_clock);
    glance.cached_clock=clocktext!=NULL;
#endif
    if(!clocktext)clocktext=label(glance.time_area,0,55,W,&dial_126,WHITE,"");
    glance.stack=box(root,20,256,370,128,0,0);
    lv_obj_add_flag(glance.stack,LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_set_style_bg_opa(glance.stack,0,0);
    mono_refresh(false);
}
static void mono_preview(lv_obj_t *p,unsigned accent){
    label(p,5,39,194,UI_META,GRAY,"12月24日   周四");
    label(p,5,73,194,&dial_48,WHITE,"10:28");
    lv_obj_t *card=box(p,12,127,180,48,15,0x202a30);
    label(card,0,14,180,UI_META,accent,"通知");
}

int mono_clock_y(void){return glance.time_area?203-102*glance.progress/1000:203;}
