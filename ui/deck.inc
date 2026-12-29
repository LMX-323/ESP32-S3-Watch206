#include "chrono.h"
#include "focus.h"
enum { STORE_DECK=7, CHOICE=110, VISIBLE=120 };
typedef struct {uint8_t version,mask,wifi,grid[9],cards[7];} deck_prefs;
static deck_prefs deck={1,15,1,
    {ACTIVITY,TIMER,CODEX,ALARMS,STOPWATCH,POMODORO,MONTH_VIEW,PICKER,SETTINGS},
    {ACTIVITY,TIMER,CODEX,ALARMS,STOPWATCH,POMODORO,MONTH_VIEW}};
static int section,origin,scroll_y;
#ifdef WATCH206_MUSIC
// Keep the 19-byte B16 deck intact for old builds. Store only the insertion point.
enum { STORE_MUSIC_POSITION=21, STORE_FLOW_POSITION=24, GRID_COUNT=11 };
static uint8_t music_position=4,flow_position=9;
static uint8_t grid_order[GRID_COUNT];
#else
enum { GRID_COUNT=9 };
#define grid_order deck.grid
#endif
static int grid_y;

static char names[2][100];
static bool provided[2];
// Keep both ends inside the rounded glass, including the battery terminal.
enum { STATUS_INSET=64, CELL_X=W-STATUS_INSET-45 };
typedef struct {
    lv_obj_t *bar,*radio_icons[2],*charge,*number,*local_time;
} status_bar;
static status_bar live_status,preview_status;
static void load_deck(void){
#ifdef WATCH206_MUSIC
    uint8_t pos;
    if(svc_read(STORE_MUSIC_POSITION,&pos,sizeof pos)==sizeof pos && pos<GRID_COUNT-1)
        music_position=pos;
    if(svc_read(STORE_FLOW_POSITION,&pos,sizeof pos)==sizeof pos && pos<GRID_COUNT)
        flow_position=pos;
#endif
    deck_prefs p;
    if(svc_read(STORE_DECK,&p,sizeof p)!=sizeof p || p.version!=1 || p.wifi>1 || p.mask>127)return;
    for(int i=0;i<9;i++){
        if(!memchr(p.grid,deck.grid[i],9))return;
        if(i<7 && !memchr(p.cards,deck.cards[i],7))return;
    }
    deck=p;
}
static void save_deck(void){svc_write(STORE_DECK,&deck,sizeof deck);}
static bool enabled(int i){return i?opt.bt:deck.wifi;}
static bool connected(int i){return enabled(i) && (names[i][0] || (i && !provided[i] && phone_session()));}
static bool deck_refresh(int action);
unsigned battery_radio_flags(void){return connected(0)|(connected(1)<<1);}

// Move just the 54 x 28 switch. Keep the current fraction so a second tap
// reverses the thumb mid-flight instead of starting from the opposite stop.
static lv_obj_t *switches[7];
static void switch_position(void *o,int32_t value){
    lv_obj_t *thumb=lv_obj_get_child(o,0);
    lv_obj_set_user_data(o,(void*)(intptr_t)value);
    int stretch=(value*(255-value)+2048)/4096;
    lv_obj_set_x(thumb,3+(26*value+127)/255-stretch/2);
    lv_obj_set_width(thumb,22+stretch);
    lv_obj_set_style_bg_color(o,lv_color_mix(C(accent_color()),C(UI_DIM),value),0);
}
static void switch_to(lv_obj_t *track,bool on){
    int from=(int)(intptr_t)lv_obj_get_user_data(track);
    animate_ui(track,switch_position,from,on?255:0,185);
}
static lv_obj_t *make_switch(lv_obj_t *row,int y,bool on){
    lv_obj_t *track=box(row,297,y,54,28,14,on?accent_color():UI_DIM);
    box(track,on?29:3,3,22,22,11,WHITE);
    lv_obj_set_user_data(track,(void*)(intptr_t)(on?255:0));
    return track;
}
#ifdef WATCH206_WIRELESS
#include "wireless.inc"
static const lv_font_t *connection_font(void){return &wrist_21;}
#else
static const lv_font_t *connection_font(void){return UI_META;}
#endif
static const char *connection(int i){
#ifdef WATCH206_WIRELESS
    return radio_text(i);
#else
    if(!enabled(i))return "已关闭";
    if(!connected(i))return "未连接";
    return names[i][0]?names[i]:"模拟手机";
#endif
}
void watch_connection(bool wifi,const char *name){
    int i=!wifi;provided[i]=true;
    snprintf(names[i],sizeof names[i],"%s",enabled(i)&&name?name:"");
    if(watch_asleep() || !live_status.bar)return;
    status_update(POWER);
    if(watch_current()==CONTROL)deck_refresh(0);
    else if(watch_current()==SETTINGS)request(SETTINGS);
}
static void battery_text(lv_obj_t *number,unsigned level){
    char buf[8]="--";if(level<=100)snprintf(buf,sizeof buf,"%u",level);
    int x=0,l=100,r=0,b=-100,t=100;
    for(int i=0;buf[i];i++){
        lv_font_glyph_dsc_t d;
        if(!lv_font_get_glyph_dsc(&metric_17,&d,buf[i],buf[i+1]))continue;
        l=LV_MIN(l,x+d.ofs_x);r=LV_MAX(r,x+d.ofs_x+d.box_w);
        int y=metric_17.line_height-metric_17.base_line-d.ofs_y;
        b=LV_MAX(b,y);t=LV_MIN(t,y-d.box_h);
        x+=d.adv_w;
    }
    perf_label(number,buf);
    lv_obj_set_pos(number,(41-l-r)/2,(23-t-b)/2);
}
static void refresh_status(status_bar *s,unsigned mask){
    if(!s->bar || watch_asleep())return;
    if(s->local_time && (mask&MINUTE))lv_label_set_text_fmt(s->local_time,"%02d:%02d",data.hour,data.minute);
    if(!(mask&POWER))return;
    for(int i=0;i<2;i++){
        lv_obj_set_flag(s->radio_icons[i],LV_OBJ_FLAG_HIDDEN,!enabled(i));
        lv_color_t ink=C(connected(i)?WHITE:UI_DIM);
        if(!lv_color_eq(lv_obj_get_style_text_color(s->radio_icons[i],0),ink))
            lv_obj_set_style_text_color(s->radio_icons[i],ink,0);
    }
    unsigned v=data.battery<=100?data.battery:0;
    lv_obj_set_width(s->charge,(40*v+50)/100);
    lv_color_t fill=C(v<=15?0xffac4a:opt.saver?0xffd456:0xd0d7dd);
    if(!lv_color_eq(lv_obj_get_style_bg_color(s->charge,0),fill))lv_obj_set_style_bg_color(s->charge,fill,0);
    battery_text(s->number,data.battery);
}
void status_update(unsigned mask){
    if(mask&(MINUTE|POWER))transition_status_changed();
    refresh_status(&live_status,mask);
    refresh_status(&preview_status,mask);
}
void status_front(void){if(live_status.bar)lv_obj_move_foreground(live_status.bar);}
void status_clock(bool show){
    if(!live_status.bar)return;
    if(!live_status.local_time && show){
        live_status.local_time=left(live_status.bar,STATUS_INSET,15,120,UI_META,WHITE,"");
        status_update(MINUTE);
    }
    if(live_status.local_time)lv_obj_set_flag(live_status.local_time,LV_OBJ_FLAG_HIDDEN,!show);
}
static void status_create(status_bar *s,lv_obj_t *parent,bool home){
    lv_obj_t *bar=box(parent,0,home && watch_face()==4?11:0,W,STATUS_HEIGHT,0,0);
    lv_obj_add_flag(bar,UI_SPARSE);
    s->bar=bar;
#ifdef WATCH206_MUSIC
    if(watch_current()==MUSIC && music_fullscreen())lv_obj_set_style_bg_opa(bar,0,0);
    else
#endif
    if(home)lv_obj_set_style_bg_opa(bar,0,0);
    else lv_obj_set_style_pad_top(bar,6,0);
    s->local_time=home?NULL:left(bar,STATUS_INSET,15,120,UI_META,WHITE,"");
    for(int i=0;i<2;i++){
        glyph(bar,CELL_X-73+i*34,9,i?RADIO:WIFI,WHITE);
        s->radio_icons[i]=lv_obj_get_child(bar,-1);
    }
    lv_obj_t *cell=box(bar,CELL_X,15,40,22,6,0x969fa8);
    lv_obj_set_style_clip_corner(cell,true,0);
    s->charge=box(cell,0,0,0,22,0,0);
    box(bar,CELL_X+42,21,3,10,2,0x969fa8);
    s->number=left(cell,0,0,40,&metric_17,0,"");
    refresh_status(s,ALL);
}
// Share the same cap geometry across touch sliders and animated meters.
static void progress_draw(lv_event_t *e){
    lv_obj_t *track=lv_event_get_target_obj(e);
    int width=(int)(intptr_t)lv_obj_get_user_data(track);
    if(width<=0)return;
    lv_area_t a;lv_obj_get_coords(track,&a);
    a.x2=a.x1+width-1;
    lv_layer_t *l=lv_event_get_layer(e);
    if(l->_clip_area.x1>a.x2)return;
    lv_draw_rect_dsc_t d;lv_draw_rect_dsc_init(&d);
    d.radius=lv_obj_get_style_radius(track,0);
    d.bg_color=C((unsigned)(uintptr_t)lv_event_get_user_data(e));d.bg_opa=l->opa;
    lv_draw_rect(l,&d,&a);
}
lv_obj_t *progress_track(lv_obj_t *parent,int x,int y,int w,int h,unsigned background,unsigned ink){
    lv_obj_t *track=box(parent,x,y,w,h,(h+1)/2,background);
    lv_obj_set_user_data(track,(void*)(intptr_t)-1);
    lv_obj_add_event_cb(track,progress_draw,LV_EVENT_DRAW_MAIN,(void*)(uintptr_t)ink);
    return track;
}
static lv_obj_t *slider_track(lv_obj_t *parent,int y,int width,int icon){
    lv_obj_t *track=progress_track(parent,20,y,370,60,PANEL,UI_LIGHT);
    lv_obj_set_user_data(track,(void*)(intptr_t)width);
    glyph(track,13,13,icon,DARK);
    lv_obj_add_flag(track,LV_OBJ_FLAG_CLICKABLE|LV_OBJ_FLAG_PRESS_LOCK|LV_OBJ_FLAG_EVENT_BUBBLE);
    return track;
}
static void slider_move(void *track,int32_t width){
    int prior=(int)(intptr_t)lv_obj_get_user_data(track);
    if(prior==width)return;
    lv_obj_set_user_data(track,(void*)(intptr_t)width);
    if(prior<0)return;
    lv_area_t a;lv_obj_get_coords(track,&a);
    int radius=lv_obj_get_style_radius(track,0);
    a.x2=a.x1+LV_MAX(prior,width)-1;
    // Only the moving cap changes, unless the two caps overlap.
    if(LV_MIN(prior,width)>=2*radius)a.x1+=LV_MIN(prior,width)-radius-1;
    lv_obj_invalidate_area(track,&a);
}
void progress_value(lv_obj_t *track,int width){
    int from=(int)(intptr_t)lv_obj_get_user_data(track);
    int to=LV_CLAMP(0,width,lv_obj_get_style_width(track,0));
    lv_anim_t *a=lv_anim_get(track,slider_move);
    if(a && a->end_value==to)return;
    if(!a && from==to)return;
    // A mounted face already shows current values on wake. Small ticks
    // should never keep the refresh timer busy between readings.
    if((from<0 && watch_current()==HOME) || LV_ABS(to-from)<14 ||
       power_state()!=P_ACTIVE || gesture_navigating() || alert_active()){
        if(a)lv_anim_delete(track,slider_move);
        slider_move(track,to);
    }else animate_from(track,slider_move,LV_MAX(0,from),to,from<0?285:214,0,NULL);
}
static void brightness(lv_event_t *e){
    static int start,value,start_y,axis;
    lv_point_t p;lv_indev_get_point(lv_indev_active(),&p);
    if(lv_event_get_code(e)==LV_EVENT_PRESSED){start=p.x;start_y=p.y;axis=0;value=opt.brightness;return;}
    if(!axis && LV_MAX(LV_ABS(p.x-start),LV_ABS(p.y-start_y))>=6){
        axis=LV_ABS(p.x-start)>LV_ABS(p.y-start_y)?1:2;
        if(axis==1)gesture_block();
    }
    if(axis!=1)return;
    int next=LV_CLAMP(10,value+(p.x-start)*90/310,100);
    if(next==(int)opt.brightness)return;
    opt.brightness=next;
    slider_move(slider_fill,60+310*(opt.brightness-10)/90);
    shell_dim(false);
}
#ifdef WATCH206_MUSIC
static lv_obj_t *speaker_fill,*speaker_icon;
static void adjust_volume(lv_event_t *e){
    static lv_point_t start;
    static int value,axis;
    lv_event_code_t event=lv_event_get_code(e);
    if(event==LV_EVENT_RELEASED || event==LV_EVENT_PRESS_LOST){
        uint8_t v=system_volume();
        if(axis==1 && v!=value)svc_write(STORE_VOLUME,&v,sizeof v);
        axis=0;return;
    }
    lv_point_t p;lv_indev_get_point(lv_indev_active(),&p);
    if(event==LV_EVENT_PRESSED){start=p;value=system_volume();axis=0;return;}
    int dx=p.x-start.x,dy=p.y-start.y;
    if(!axis && LV_MAX(LV_ABS(dx),LV_ABS(dy))>=6){
        axis=LV_ABS(dx)>LV_ABS(dy)?1:2;
        if(axis==1)gesture_block();
    }
    if(axis!=1)return;
    unsigned v=LV_CLAMP(0,value+dx*100/310,100);
    unsigned prev=system_volume();
    if(v==prev)return;
    atomic_store(&master_volume,v);
    slider_move(speaker_fill,60+310*v/100);
    if(!v || !prev || (prev>50)!=(v>50))lv_obj_invalidate(speaker_icon);
}
#endif
static void manage_radio(lv_event_t *e){
    if(!gesture_cancelled())request((int)(intptr_t)lv_event_get_user_data(e));
}
// Ease up to reading speed over the first six pixels, cruise, then ease out.
// Keep both pauses entirely still. The hidden reset happens between fades.
static void marquee(void *o,int32_t elapsed){
    int span=(lv_obj_get_width(o)-154)*30;
    if(span<=0)return;
    int ramp=LV_MIN(180,span),travel=span+ramp;
    int t=LV_CLAMP(0,elapsed-600,travel),left=travel-t;
    int x=t<ramp?t*t/(2*ramp):left<ramp?span-left*left/(2*ramp):t-ramp/2;
    int fade=LV_CLAMP(0,elapsed-travel-1200,300);
    int u=LV_ABS(150-fade);
    lv_obj_set_x(o,fade>=150?0:-(x+15)/30);
    perf_num(o,LV_STYLE_TEXT_OPA,255*u*u*(450-2*u)/(150*150*150));
}
static void radio_name(lv_obj_t *text,int i){
    const char *name=connection(i);
    if(!strcmp(lv_label_get_text(text),name))return;
    lv_anim_delete(text,marquee);
    lv_label_set_text(text,name);
    perf_num(text,LV_STYLE_TEXT_OPA,255);
    lv_obj_update_layout(text);
    int width=lv_obj_get_width(text);
    if(width<=154){lv_obj_set_x(text,(154-width)/2);return;}
    int span=(width-154)*30,duration=span+LV_MIN(180,span)+1500;
    lv_anim_t a;lv_anim_init(&a);lv_anim_set_var(&a,text);
    lv_anim_set_exec_cb(&a,marquee);lv_anim_set_values(&a,0,duration);
    lv_anim_set_duration(&a,duration);lv_anim_set_repeat_count(&a,LV_ANIM_REPEAT_INFINITE);
    lv_anim_start(&a);
}
#ifndef WATCH206_MUSIC
// Draw the large control symbols directly, without scaling the status bar
// glyphs or creating a temporary transformed layer.
static void control_symbol(lv_event_t *e){
    lv_obj_t *o=lv_event_get_target_obj(e);
    lv_area_t a;lv_obj_get_coords(o,&a);
    int x=a.x1+28,y=a.y1+28;
    unsigned ink=lv_color_to_u32(lv_obj_get_style_text_color(o,0))&0xffffff;
    lv_layer_t *l=lv_event_get_layer(e);
    #define LINE(x0,y0,x1,y1) stroke(l,x+(x0),y+(y0),x+(x1),y+(y1),4,ink)
    switch((int)(intptr_t)lv_event_get_user_data(e)){
    case WIFI:
        for(int r=29;r>=9;r-=10)icon_arc(l,x,y+9,r,219,321,5,ink);
        stroke(l,x,y+16,x,y+17,6,ink);
        break;
    case RADIO:
        LINE(-13,-11,12,9);LINE(12,9,0,18);LINE(0,18,0,-18);
        LINE(0,-18,12,-9);LINE(12,-9,-13,11);
        break;
    case DND:
        icon_arc(l,x,y,21,4,266,4,ink);
        icon_arc(l,x+17,y-17,21,84,186,4,ink);
        break;
    case SAVE_POWER:
        LINE(4,-19,-15,2);LINE(-15,2,2,2);LINE(2,2,-4,19);
        LINE(-4,19,15,-2);LINE(15,-2,-2,-2);LINE(-2,-2,4,-19);
        break;
    }
    #undef LINE
}
#endif
typedef struct {
    lv_obj_t *tile,*icon,*name,*status;
    int top,value;
    bool on;
} control_tile;
static control_tile tiles[4];
static const int control_ids[]={WIFI,RADIO,DND,SAVE_POWER};
static bool control_on(int i){return i<2?enabled(i):i==2?opt.dnd:opt.saver;}

static void control_tint(void *o,int32_t value){
    int i=0;
    while(i<4 && tiles[i].tile!=o)i++;
    if(i==4)return;
    control_tile *t=&tiles[i];
    lv_obj_set_style_bg_color(o,lv_color_mix(C(SKY),C(PANEL),value),0);
    // Invert the foreground at the contrast crossover, never fade it
    // through the same luminance as the surface behind it.
    if((value>=126)!=(t->value>=126)){
        lv_color_t ink=C(value>=126?DARK:WHITE);
        lv_obj_set_style_text_color(t->icon,ink,0);
        lv_obj_set_style_text_color(t->name,ink,0);
        if(i<2)lv_obj_set_style_text_color(t->status,value>=126?ink:C(GRAY),0);
    }
    t->value=value;
    int y=t->top;
#ifdef WATCH206_MUSIC
    if(i==3){
        y-=(value*14+127)/255;
        lv_obj_set_y(t->name,y+41);
        perf_num(t->status,LV_STYLE_TEXT_OPA,value);
    }
#endif
    lv_obj_set_y(t->icon,y-(value*(255-value)+2048)/4096);
}
static void controls(lv_obj_t *parent){
    lv_obj_t *track=slider_fill=slider_track(parent,56,60+310*(opt.brightness-10)/90,SUN);
    lv_obj_add_event_cb(track,brightness,LV_EVENT_PRESSED,NULL);
    lv_obj_add_event_cb(track,brightness,LV_EVENT_PRESSING,NULL);
#ifdef WATCH206_MUSIC
    lv_obj_t *sound=speaker_fill=slider_track(parent,126,60+310*system_volume()/100,SPEAKER_ICON);
    speaker_icon=lv_obj_get_child(sound,-1);
    lv_obj_add_event_cb(sound,adjust_volume,LV_EVENT_PRESSED,NULL);
    lv_obj_add_event_cb(sound,adjust_volume,LV_EVENT_PRESSING,NULL);
    lv_obj_add_event_cb(sound,adjust_volume,LV_EVENT_RELEASED,NULL);
    lv_obj_add_event_cb(sound,adjust_volume,LV_EVENT_PRESS_LOST,NULL);
    const int top_y=196,height=135,width=180;
#else
    const int top_y=126,height=174,width=174;
#endif
    const char *titles[]={"Wi-Fi","蓝牙","勿扰","省电"};
    for(int i=0;i<4;i++){
        bool on=control_on(i);
        unsigned ink=on?DARK:WHITE;
        lv_obj_t *p=ui_surface(parent,20+i%2*190,top_y+i/2*(height+10),width,height,24,on?SKY:PANEL,control_ids[i],on);
        control_tile *t=&tiles[i];
        *t=(control_tile){.tile=p,.value=on?255:0,.on=on};
        // Center the entire stack. The label and scrolling status share the
        // same anchors for all connection states, including an empty SSID.
        bool has_status=i<2;
#ifdef WATCH206_MUSIC
        int top=t->top=(height-(has_status?98:70))/2;
        if(i==3 && on)top-=14;
        glyph(p,(width-35)/2,top,control_ids[i],ink);
        t->icon=lv_obj_get_child(p,-1);
        t->name=label(p,0,top+41,width,UI_BODY,ink,titles[i]);
        if(i==3){
            t->status=label(p,0,t->top+59,width,UI_META,DARK,"45% / 15 秒");
            perf_num(t->status,LV_STYLE_TEXT_OPA,t->value);
        }
        int status_y=top+73;
#else
        int top=(height-(has_status?100:78))/2;
        t->top=top+20-28;
        lv_obj_t *icon=t->icon=box(p,59,t->top,56,56,0,0);
        lv_obj_set_style_bg_opa(icon,0,0);
        lv_obj_set_style_text_color(icon,C(ink),0);
        lv_obj_add_event_cb(icon,control_symbol,LV_EVENT_DRAW_MAIN,(void*)(intptr_t)control_ids[i]);
        t->name=label(p,0,top+(has_status?51:57),174,UI_BODY,ink,titles[i]);
        int status_y=top+83;
#endif
        if(has_status){
            lv_obj_add_event_cb(p,manage_radio,LV_EVENT_LONG_PRESSED,(void*)(intptr_t)(SET_WIFI+i));
            lv_obj_t *clip=box(p,(width-154)/2,status_y,154,26,0,0);
            lv_obj_set_style_bg_opa(clip,0,0);
            t->status=label(clip,0,0,LV_SIZE_CONTENT,connection_font(),on?ink:GRAY,"");
            radio_name(t->status,i);
        }
    }
}
#ifdef WATCH206_DAILY
LV_FONT_DECLARE(gesture_font)
#endif
enum { BAT_SETTINGS=185,BAT_TIMEOUT=186,BAT_AOD=187,BAT_MONITOR=188,BAT_INTERVAL=195 };
static bool battery_timeout_open;
static lv_obj_t *battery_card,*battery_track;
static void battery_data_card(lv_obj_t *card){
#ifdef WATCH206_IOS
    const lv_font_t *f=&wrist_21;
#else
    const lv_font_t *f=UI_BODY;
#endif
    battery_metrics m=battery_monitor_metrics(svc_mono_ms());
    bool tracking=battery_monitor_enabled();
    unsigned percent=m.percent<=100?m.percent:data.battery;
    char b[80];

    if(percent<=100)snprintf(b,sizeof b,"%u%%",percent);else snprintf(b,sizeof b,"--%%");
    left(card,16,8,146,&watch_34,MINT,b);
    const char *state=m.state==BAT_CHARGING?"充电中":m.state==BAT_FULL?"已充满":m.state==BAT_EXTERNAL?"外部供电":m.state==BAT_DISCHARGE?"电池供电":"状态未知";
    ui_line(card,150,15,202,f,GRAY,state,LV_TEXT_ALIGN_RIGHT);
    if(m.mv)snprintf(b,sizeof b,"%u mV",m.mv);else snprintf(b,sizeof b,"-- mV");
    left(card,16,50,160,f,WHITE,b);
    if(m.estimate_valid)snprintf(b,sizeof b,"估 %u.%u%%/h",m.rate_tenths/10,m.rate_tenths%10);
    else snprintf(b,sizeof b,"--%%/h");
    ui_line(card,185,50,168,f,WHITE,b,LV_TEXT_ALIGN_RIGHT);
    // Missing quarter-hour slots remain gaps, not zero or invented samples.
    for(unsigned i=0;i<BAT_HISTORY;i++){
        battery_point p;
        if(!battery_monitor_history(BAT_HISTORY-1-i,&p)||p.percent>100)continue;
        int h=LV_MAX(1,(int)p.percent*36/100);
        box(card,16+(int)i*3,110-h,2,h,0,p.state==BAT_DISCHARGE?MINT:SKY);
    }
    left(card,16,113,160,f,GRAY,"24 h");
    if(m.estimate_valid)snprintf(b,sizeof b,"约 %u h",m.remaining_minutes/60);
    else snprintf(b,sizeof b,"续航 --");
    ui_line(card,165,113,188,f,GRAY,b,LV_TEXT_ALIGN_RIGHT);
    snprintf(b,sizeof b,"亮屏 %llu m  息屏 %llu m",(unsigned long long)(m.screen_on_ms/60000),(unsigned long long)(m.screen_off_ms/60000));
    left(card,16,138,345,f,WHITE,b);
    snprintf(b,sizeof b,"亮屏 %u 次",m.screen_wakes);
    if(m.light_supported)snprintf(b,sizeof b,"浅睡 %llu m  亮屏 %u 次",(unsigned long long)(m.light_sleep_ms/60000),m.screen_wakes);
    bat_tf_state tf=battery_monitor_status();
    const char *status=tf==BAT_TF_PENDING?"TF 检查或保存中":tf==BAT_TF_BUSY?"TF 占用，暂停记录":tf==BAT_TF_NO_CARD?"请插入 TF 卡":tf==BAT_TF_ERROR?"TF 记录失败":tf==BAT_TF_OFF?"监控已关闭":b;
    left(card,16,158,345,f,GRAY,tracking && tf==BAT_TF_READY?b:status);
}
static void battery_settings(void){
#ifdef WATCH206_IOS
    const lv_font_t *f=&wrist_21;
#else
    const lv_font_t *f=UI_BODY;
#endif
    char b[80];
    bool tracking=battery_monitor_requested();
    label(root,72,49,266,f,WHITE,"电池");
    battery_card=box(root,20,84,370,180,20,PANEL);
    battery_data_card(battery_card);
    lv_obj_t *row=ui_surface(root,20,268,370,37,16,PANEL,SAVE_POWER,false);
    left(row,20,7,240,f,WHITE,"省电模式");
    make_switch(row,4,opt.saver);
    row=ui_surface(root,20,309,370,37,16,PANEL,BAT_TIMEOUT,false);
    left(row,20,7,240,f,WHITE,"自动息屏");
    snprintf(b,sizeof b,"%u s >",system_effective_timeout());
    ui_line(row,252,7,95,f,GRAY,b,LV_TEXT_ALIGN_RIGHT);
    row=ui_surface(root,20,350,370,37,16,PANEL,BAT_AOD,false);
    left(row,20,7,240,f,WHITE,"息屏常显 AOD");
    make_switch(row,4,power_aod_enabled());
    row=ui_surface(root,20,391,370,37,16,PANEL,BAT_MONITOR,false);
    left(row,20,7,240,f,WHITE,"电量监控");
    battery_track=make_switch(row,4,tracking);
    row=ui_surface(root,20,432,370,37,16,PANEL,BAT_INTERVAL,false);
    left(row,20,7,240,f,WHITE,"记录间隔");
    snprintf(b,sizeof b,"%u min >",battery_monitor_interval());
    ui_line(row,252,7,95,f,GRAY,b,LV_TEXT_ALIGN_RIGHT);
}
void battery_panel_refresh(void){
    if(watch_current()!=SETTINGS || watch_asleep() || section!=BAT_SETTINGS || alert_active())return;
    lv_indev_t *dev=lv_indev_get_next(NULL);
    if(dev && lv_indev_get_state(dev)==LV_INDEV_STATE_PRESSED)return;
    if(battery_card && lv_obj_is_valid(battery_card)){lv_obj_clean(battery_card);battery_data_card(battery_card);}
    if(battery_track && lv_obj_is_valid(battery_track) && ((intptr_t)lv_obj_get_user_data(battery_track)!=0)!=battery_monitor_requested())
        switch_to(battery_track,battery_monitor_requested());
}
static void settings(void){
    if(section==BAT_SETTINGS){battery_settings();return;}
    #ifdef WATCH206_IOS
    const char *title[]={"Wi-Fi","蓝牙","电池","主题色","表盘管理","卡片管理"};
    const int ids[]={SET_WIFI,SET_BT,BAT_SETTINGS,THEME,PICKER,MANAGE};
    const int icons[]={WIFI,RADIO,ENERGY,THEME,PICKER,MANAGE};
#else
    const char *title[]={"Wi-Fi","蓝牙","自动息屏","主题色","表盘管理","卡片管理"};
    const int ids[]={SET_WIFI,SET_BT,TIMEOUT,THEME,PICKER,MANAGE};
    const int icons[]={WIFI,RADIO,TIMER,THEME,PICKER,MANAGE};
#endif
    const char *times[]={"常亮","15 秒","30 秒","60 秒"};
    const char *themes[]={"薄荷","淡紫","橙色"};
    const unsigned hues[]={SKY,SKY,CORAL,LILAC,LILAC,MINT};
    if(!section){
        ui_header("设置");
        int y=86;
        for(int g=0;g<3;g++){
#ifdef WATCH206_MQTT
            int h=51,n=g?2:3;
#else
            int h=61,n=2;
#endif
            lv_obj_t *group=box(root,20,y,370,h*n,16,PANEL);
            y+=h*n+11;
            lv_obj_add_flag(group,LV_OBJ_FLAG_EVENT_BUBBLE);
            for(int j=0;j<n;j++){
                int i=g*2+j;
                const char *v=i<2?connection(i):i==2?(ids[i]==BAT_SETTINGS?(opt.saver?"省电":""):times[opt.timeout]):i==3?themes[opt.theme]:"";
                int id=ids[i],icon=icons[i];
                const char *name=title[i];
                const lv_font_t *font=UI_BODY,*vf=i<2?connection_font():UI_META;
#ifdef WATCH206_IOS
                if(i==2)font=vf=&wrist_21;
#endif
                unsigned hue=hues[i];
#ifdef WATCH206_MQTT
                if(j==2){
                    id=MQ_OPEN;icon=CLOUD;name="数据同步";v=mq_mode_label();
                    font=vf=&wrist_21;hue=TEAL;
                }
#endif
                lv_obj_t *row=ui_surface(group,0,j*h,370,h,16,PANEL,id,false);
                glyph(row,12,(h-35)/2,icon,hue);
                left(row,58,(h-font->line_height)/2,130,font,WHITE,name);
                ui_line(row,183,(h-vf->line_height)/2,145,vf,GRAY,v,LV_TEXT_ALIGN_RIGHT);
                label(row,332,(h-UI_BODY->line_height)/2,30,UI_BODY,GRAY,">");
                if(j)box(group,58,j*h-1,300,1,0,UI_TRACK);
            }
        }
        return;
    }
    int count=section==MANAGE?7:section==TIMEOUT?4:section==THEME?3:1;
#ifdef WATCH206_MQTT
    if(section==MQ_OPEN){mq_render();return;}
#endif
    ui_header(count==4?"自动息屏":title[count==7?5:count==3?3:section-SET_WIFI]);
#ifdef WATCH206_WIRELESS
    if(count==1){wireless_details(section-SET_WIFI);return;}
#endif
    for(int i=0;i<count;i++){
        int k=count==4?(i+1)%4:i;
        int id=count==7?VISIBLE+i:count==1?(section==SET_WIFI?WIFI:RADIO):CHOICE+k;
        const char *name=count==7?registry[deck.cards[i]].name:count==4?times[k]:count==3?themes[k]:connection(section-SET_WIFI);
        bool on=count==7?(deck.mask>>i)&1:count==4?opt.timeout==(unsigned)k:count==3?opt.theme==(unsigned)k:enabled(section-SET_WIFI);
        lv_obj_t *row=ui_surface(root,20,85+i*57,370,54,16,PANEL,id,false);
        ui_line(row,20,14,264,UI_BODY,WHITE,name,LV_TEXT_ALIGN_LEFT);
        if(count==1 || count==7){
            switches[i]=make_switch(row,13,on);
        }else if(on)glyph(row,304,10,CHECKMARK,accent_color());
    }
#ifdef WATCH206_DAILY
    if(section==TIMEOUT){
        for(int i=0;i<2;i++){
            bool on=i?lower_enabled:raise_enabled;
            lv_obj_t *row=ui_surface(root,20,328+60*i,370,54,16,PANEL,i?LOWER_WRIST:MOTION,false);
            ui_line(row,20,15,245,&gesture_font,WHITE,i?"放腕息屏":"抬腕亮屏",LV_TEXT_ALIGN_LEFT);
            switches[i]=make_switch(row,13,on);
        }
    }
#endif
}
// Toggle actions change only their own controls. Do not remount the screen,
// destroy a neighbouring marquee, or send a full frame for one switch.
static bool deck_refresh(int action){
    if(watch_current()==CONTROL && !watch_asleep() && live_status.bar){
        if(action && action!=WIFI && action!=RADIO && action!=DND && action!=SAVE_POWER)return false;
        for(int i=0;i<4;i++){
            control_tile *t=&tiles[i];
            if(i<2)radio_name(t->status,i);
            bool on=control_on(i);
            if(t->on==on)continue;
            t->on=on;
            lv_obj_set_style_bg_color(t->tile,C(on?UI_PRESSED_BRIGHT:UI_PRESSED),LV_STATE_PRESSED);
            animate_ui(t->tile,control_tint,t->value,on?255:0,195);
        }
        if(action==WIFI || action==RADIO || action==SAVE_POWER)status_update(POWER);
        return true;
    }
    if(watch_current()!=SETTINGS || watch_asleep())return false;
    if(section==MANAGE && action>=VISIBLE && action<VISIBLE+7){
        int i=action-VISIBLE;
        switch_to(switches[i],(deck.mask>>i)&1);
        return true;
    }
#ifdef WATCH206_DAILY
    if(section==TIMEOUT && (action==MOTION || action==LOWER_WRIST)){
        bool lower=action==LOWER_WRIST;
        switch_to(switches[lower],lower?lower_enabled:raise_enabled);
        return true;
    }
#endif
#ifndef WATCH206_WIRELESS
    if((section==SET_WIFI && action==WIFI) || (section==SET_BT && action==RADIO)){
        int i=section==SET_BT;
        switch_to(switches[0],enabled(i));
        lv_obj_t *row=lv_obj_get_parent(switches[0]);
        perf_label(lv_obj_get_child(row,0),connection(i));
        status_update(POWER);
        return true;
    }
#endif
    return false;
}
static struct {
    lv_obj_t *item[GRID_COUNT],*sub[GRID_COUNT],*value[GRID_COUNT],*list,*rail,*thumb,*pressed;
    int slot[GRID_COUNT],n,held,picked,offset_x,offset_y,top,limit;
    int position,start,carry,entrance,lead,lag;
    uint32_t moved_at;
    unsigned events;
    bool grid,brake,engaged;
} view;
unsigned system_card(void){return scroll_y/110;}
static void duration_text(char *s,unsigned sec){
    if(sec>=3600)snprintf(s,32,"%02u:%02u:%02u",sec/3600,sec/60%60,sec%60);
    else snprintf(s,32,"%02u:%02u",sec/60,sec%60);
}
static int subtitle_width(const char *text){
    lv_point_t extent;
    lv_text_get_size(&extent,text,&card_18,0,0,LV_COORD_MAX,LV_TEXT_FLAG_NONE);
    return extent.x;
}
static unsigned card_events(int id){
    switch(id){
    case ACTIVITY:return STEPS;
    case TIMER:return COUNTDOWN;
    case CODEX:return TASK;
    case POMODORO:case STOPWATCH:return MINUTE|SECOND;
    default:return MINUTE;
    }
}
void shell_update(unsigned mask){
    for(int i=0;i<view.n;i++){
        int id=deck.cards[view.slot[i]];
        if(!(mask&card_events(id)))continue;
        char sub[100]="",value[48]="";
        const char *rule=NULL;
        switch(id){
        case ACTIVITY:
            if(!data.goal && !data.demo){strcpy(sub,"暂无数据");strcpy(value,"--");break;}
            if(data.goal>=1000)snprintf(sub,sizeof sub,"目标 %u,%03u 步",data.goal/1000,data.goal%1000);
            else snprintf(sub,sizeof sub,"目标 %u 步",data.goal);
            if(subtitle_width(sub)>183)
                snprintf(sub,sizeof sub,"目标 %u 步",data.goal);
            format_steps(value,sizeof value);break;
        case TIMER:
            strcpy(sub,watch_running()?"进行中":!watch_seconds()?"已结束":(unsigned)watch_seconds()==watch_timer_duration()?"未开始":"已暂停");
            duration_text(value,watch_seconds());break;
        case CODEX:bridge_summary(sub,value);break;
        case ALARMS:
            alarm_summary(value,&rule);strcpy(sub,rule);
            lv_color_t ink=C(value[0]=='-'?GRAY:WHITE);
            if(!lv_color_eq(ink,lv_obj_get_style_text_color(view.value[i],0)))
                lv_obj_set_style_text_color(view.value[i],ink,0);
            break;
        case STOPWATCH:strcpy(sub,chrono_running()?"进行中":"秒表");duration_text(value,chrono_elapsed()/1000);break;
        case POMODORO:strcpy(sub,focus_resting()?"休息":"专注");duration_text(value,(focus_remaining()+999)/1000);break;
        case MONTH_VIEW:snprintf(sub,sizeof sub,"%d 月",data.month);snprintf(value,sizeof value,"%d 日",data.day);break;
        }
        const lv_font_t *sub_font=id==ACTIVITY && subtitle_width(sub)>183?UI_META:&card_18;
#ifdef WATCH206_MQTT
        if(id==CODEX && !data.demo)sub_font=&wrist_21;
#endif
        if(lv_obj_get_style_text_font(view.sub[i],0)!=sub_font)lv_obj_set_style_text_font(view.sub[i],sub_font,0);
        perf_label(view.sub[i],sub);
        if(id==ACTIVITY && strlen(value)>7)snprintf(value,sizeof value,"%u",data.steps);
        const lv_font_t *font=id!=CODEX && strlen(value)>7?UI_BODY:&metric_31;
#ifdef WATCH206_MQTT
        if(id==CODEX && !strcmp(value,"空闲"))font=&wrist_21;
#endif
        if(id==ACTIVITY && strlen(value)>=10)font=UI_META;
        if(lv_obj_get_style_text_font(view.value[i],0)!=font)lv_obj_set_style_text_font(view.value[i],font,0);
        lv_obj_set_y(view.value[i],(99-font->line_height)/2);
        perf_label(view.value[i],value);
    }
}
// The widest four-character caption and the lifted tile both fit in 84 px.
enum { GRID_PITCH=139, GRID_HEIGHT=128, GRID_VIEW=GRID_PITCH*3, GRID_INSET=16,
       CARD_VIEW=429, CARD_PITCH=110 };
static int item_x(int i){
    if(!view.grid)return 0;
    return i==view.n-1 && view.n%3==1?127:i%3*127;
}
static int item_y(int i){return view.grid?i/3*GRID_PITCH:view.top+i*CARD_PITCH;}
static void commit_order(void){
#ifdef WATCH206_MUSIC
    if(view.grid){
        for(int i=0,j=0;i<GRID_COUNT;i++){
            if(grid_order[i]==TRANSFER){
                if(flow_position!=i){
                    flow_position=i;svc_write(STORE_FLOW_POSITION,&flow_position,1);
                }
            }else if(grid_order[i]!=MUSIC)deck.grid[j++]=grid_order[i];
            else if(j!=music_position){
                music_position=j;
                svc_write(STORE_MUSIC_POSITION,&music_position,sizeof music_position);
            }
        }
    }
#endif
    save_deck();
}
#include "deck_motion.inc"
static void build_deck(lv_obj_t *parent,bool grid){
    memset(&view,0,sizeof view);view.held=-1;
    view.grid=grid;
    view.entrance=1000;
    int height=grid?GRID_VIEW:CARD_VIEW;
    view.list=box(parent,20,57,370,height,0,0);
    // The page already supplies an opaque black background. Avoid painting
    // that same area again for the viewport and every unpressed icon.
    lv_obj_set_style_bg_opa(view.list,LV_OPA_TRANSP,0);
#ifdef WATCH206_MUSIC
    if(view.grid){
        for(int i=0,j=0;i<GRID_COUNT;i++)
            grid_order[i]=i==flow_position?TRANSFER:(i-(i>flow_position)==music_position?MUSIC:deck.grid[j++]);
    }
#endif
    lv_obj_add_flag(view.list,LV_OBJ_FLAG_EVENT_BUBBLE|LV_OBJ_FLAG_CLICKABLE|LV_OBJ_FLAG_PRESS_LOCK);
    lv_obj_add_event_cb(view.list,stop_on_tap,LV_EVENT_RELEASED,NULL);
    for(int i=0;i<(view.grid?GRID_COUNT:7);i++)if(view.grid || (deck.mask&(1<<i)))view.slot[view.n++]=i;
    view.top=LV_MAX(0,4-view.n)*55;view.limit=LV_MAX(0,view.n-4)*CARD_PITCH;
    if(view.grid){
        view.limit=LV_MAX(0,((view.n+2)/3)*GRID_PITCH-GRID_VIEW);
        grid_y=LV_MIN(grid_y,view.limit);
        if(view.limit){
            box(parent,399,198,4,108,2,UI_TRACK);
            view.thumb=box(parent,399,198+grid_y*60/view.limit,4,48,2,GRAY);
        }
    }else scroll_y=LV_MIN(scroll_y,view.limit);
    view.position=grid?grid_y:scroll_y;
    view.rail=box(view.list,0,-view.position,370,height+view.limit,0,0);
    lv_obj_add_event_cb(view.list,feather_rows,LV_EVENT_DRAW_POST,
                        (void*)(intptr_t)(grid?GRID_PITCH:CARD_PITCH));
    if(grid){
        lv_obj_add_flag(view.list,UI_SPARSE);
        lv_obj_add_flag(view.rail,UI_SPARSE);
    }
    lv_obj_set_style_bg_opa(view.rail,LV_OPA_TRANSP,0);
    lv_obj_add_flag(view.rail,LV_OBJ_FLAG_EVENT_BUBBLE);
    if(!view.n){
        glyph(parent,188,164,MANAGE,GRAY);label(parent,20,226,370,UI_BODY,WHITE,"卡片已全部隐藏");
        lv_obj_t *manage=ui_surface(parent,95,300,220,62,31,accent_color(),MANAGE,true);
        label(manage,0,(62-watch_22.line_height)/2,220,UI_BODY,DARK,"管理卡片");
    }
    for(int i=0;i<view.n;i++){
        int id=view.grid?grid_order[i]:deck.cards[view.slot[i]];
        const app *a=&registry[id];
        lv_obj_t *p;
        if(view.grid){
            p=box(view.rail,item_x(i),item_y(i),116,GRID_HEIGHT,0,0);
            lv_obj_add_flag(p,UI_SPARSE);
            lv_obj_set_style_bg_opa(p,LV_OPA_TRANSP,0);
            tap(p,id);
        }else p=ui_surface(view.rail,0,item_y(i),370,99,22,PANEL,id,false);
        view.item[i]=p;lv_obj_add_event_cb(p,reorder,LV_EVENT_ALL,NULL);
        if(view.grid){
            lv_obj_t *tile=box(p,21,6,74,74,LV_RADIUS_CIRCLE,launcher_color(id));
            lv_obj_set_user_data(tile,(void*)(intptr_t)id);
            glyph(p,41,26,id,a->color);
            const lv_font_t *font=&card_20;
#ifdef WATCH206_MUSIC
            if(id==MUSIC)font=&music_21;
            if(id==TRANSFER)font=&flow_21;
#endif
            label(p,GRID_INSET,89,116-2*GRID_INSET,font,WHITE,a->name);
        }else{
            glyph(p,14,12,id,a->color);left(p,56,16,139,&card_21,a->color,a->name);
            view.sub[i]=ui_line(p,17,59,183,&card_18,GRAY,"",LV_TEXT_ALIGN_LEFT);
            view.value[i]=ui_line(p,202,32,150,UI_TITLE,WHITE,"",LV_TEXT_ALIGN_RIGHT);
        }
        edge_depth(i,false);
    }
    if(!view.grid){
        unsigned mask=MINUTE;
        for(int i=0;i<view.n;i++){
            int id=deck.cards[view.slot[i]];
            mask|=card_events(id)&~SECOND;
            if((id==STOPWATCH && chrono_running()) || (id==POMODORO && focus_running()))mask|=SECOND;
        }
        view.events=mask;
    }
}
void deck_create(void){
    build_deck(root,watch_current()==LAUNCHER);
    if(!view.grid)subscribe(view.events);
}
bool launcher_icon(watch_page page,lv_area_t *bounds){
    if(!view.grid)return false;
    for(int i=0;i<view.n;i++)if(grid_order[i]==page){
        lv_area_t icon,viewport;
        lv_obj_t *tile=lv_obj_get_child(view.item[i],0);
        lv_obj_get_coords(tile,&icon);
        lv_obj_get_coords(view.list,&viewport);
        int d=lv_obj_get_style_transform_width(tile,0);
        icon.x1-=d;icon.x2+=d;icon.y1-=d;icon.y2+=d;
        // Capture the actual pressed bounds, then restore the frozen grid so
        // it is already at rest if an edge gesture uncovers it again.
        reset_tile(view.item[i]);
        if(icon.y1<viewport.y1 || icon.y2>viewport.y2 || icon.y1<0 || icon.y2>=H)return false;
        *bounds=icon;
        return true;
    }
    return false;
}
