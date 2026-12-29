#include "internal.h"

#include "notices.h"
#include "power_policy.h"
#include "battery_monitor.h"
#ifdef WATCH206_DAILY
static bool raise_enabled=true,lower_enabled=true,wrist_lit;
#define INITIAL_TIMEOUT 1
#else
#define INITIAL_TIMEOUT 0
#endif
static struct {
    unsigned brightness,timeout,theme;
    bool bt,dnd,saver;
} opt={100,INITIAL_TIMEOUT,0,true,false,false};
static const unsigned delays[]={0,15,30,60};
static const unsigned palette[]={TEAL,LILAC,GOLD};
static lv_timer_t *idle;
static lv_obj_t *shade,*slider_fill,*indicator;
static void arrival_changed(bool invalidate);
static void load_deck(void);
static void banner_clear(void);
static const char *sources[]={"Codex","计时器","消息","日历","闹钟","番茄钟","番茄钟"};
static const char *titles[]={"模拟任务已完成","倒计时结束","晚上一起去散步吗？","项目例会","闹钟响了","专注结束","休息结束"};
static const char *body[]={"打开 Codex 查看任务状态。","倒计时已结束。起身活动一下吧。","七点在公园门口见，\n沿湖走一圈吧。","今天 14:00 - 14:30\n项目例会，线上会议室。","打开闹钟可稍后提醒。","起来活动一下吧。","可以开始下一次专注。"};
static const int targets[]={CODEX,TIMER,-1,-1,ALARMS,POMODORO,POMODORO};
static const unsigned colors[]={0x55baff,0xff994e,TEAL,LILAC,0xc395ff,CORAL,TEAL};
static const char *notice_source(const notice *n){
    return *n->source?n->source:sources[n->scheduled?NOTICE_CALENDAR:n->kind];
}
static const char *headline(const notice *n){
    if(n->kind!=NOTICE_PHONE)return titles[n->kind];
    return *n->sender && !n->scheduled?n->sender:n->title;
}
const notice *shell_summary(const char **source,const char **title,const char **detail){
    if(opt.dnd || notice_locked())return NULL;
    for(unsigned i=0;i<system_count();i++){
        const notice *n=notice_at(i);
        if(n->read)continue;
        *source=notice_source(n);
        *title=headline(n);*detail="";
        return n;
    }
    return NULL;
}
bool system_saver(void){return opt.saver;}
unsigned system_brightness(void){return opt.brightness;}
unsigned system_effective_brightness(void){return policy_brightness(opt.brightness,opt.saver,power_charging());}
unsigned system_effective_timeout(void){return policy_timeout(delays[opt.timeout],opt.saver);}
unsigned accent_color(void){return palette[opt.theme];}
uint32_t system_options(void){
    unsigned gestures=0x8000u;
#ifdef WATCH206_DAILY
    gestures=(!raise_enabled<<14)|(lower_enabled<<15);
#endif
    return 0x53000000u|opt.brightness|(opt.timeout<<7)|(opt.theme<<9)|
           (opt.bt<<11)|(opt.dnd<<12)|(opt.saver<<13)|gestures;
}
static struct {unsigned owner;uint64_t until;} locks[4];
static bool charging,aod,quiet;
static uint64_t last_input;
static unsigned wakes[WAKE_COUNT];
static power_mode mode;
static lv_obj_t *ambient;
void power_note(wake_reason reason){if((unsigned)reason<WAKE_COUNT)wakes[reason]++;}
unsigned power_wakes(wake_reason reason){return (unsigned)reason<WAKE_COUNT?wakes[reason]:0;}
power_mode power_state(void){return mode;}
bool power_charging(void){return charging;}
bool power_aod_enabled(void){return aod;}
static void ambient_update(unsigned mask){
    (void)mask;
    if(ambient){
        lv_label_set_text_fmt(ambient,"%02d:%02d",data.hour,data.minute);
        power_note(WAKE_AOD);
    }
}
static void (*brightness_driver)(unsigned);
static void apply_light(void){
    if(brightness_driver)brightness_driver(mode==P_SLEEP?0:mode==P_AOD?10:system_effective_brightness());
}
void watch_bind_brightness(void (*apply)(unsigned)){
    brightness_driver=apply;
    apply_light();
}
static void power_plan(void){
    if(!idle)return;
    lv_timer_pause(idle);
    uint64_t now=svc_mono_ms(),next=UINT64_MAX;
    bool held=false;
    for(unsigned i=0;i<4;i++){
        if(!locks[i].owner)continue;
        if(locks[i].until<=now){
            locks[i].owner=0;power_note(WAKE_LOCK);
        }else{
            held=true;
            if(locks[i].until<next)next=locks[i].until;
        }
    }
    bool sleep=watch_asleep();
    power_mode target=sleep?(aod&&!opt.saver?P_AOD:P_SLEEP):
                      charging?P_CHARGE:opt.saver?P_SAVER:quiet?P_IDLE:P_ACTIVE;
    if(target!=mode){
        battery_monitor_screen(now,target!=P_SLEEP,target==P_AOD);
        mode=target;
        if(mode==P_AOD){
            ambient=label(root,5,202,400,&watch_82,0x607879,"");
            ambient_update(0);svc_subscribe(ambient_update,EVENT_MINUTE);
        }else if(ambient){
            svc_unsubscribe(ambient_update);lv_obj_delete(ambient);ambient=NULL;
        }
        apply_light();svc_publish(EVENT_POWER,mode);
    }
    if(!sleep && !charging){
        if(!quiet && !opt.saver && last_input+5000<next)next=last_input+5000;
        unsigned delay=system_effective_timeout();
        if(delay && !held && last_input+delay*1000<next)next=last_input+delay*1000;
    }
    if(next!=UINT64_MAX){
        lv_timer_set_period(idle,next>now?(uint32_t)(next-now):1);
        lv_timer_reset(idle);lv_timer_resume(idle);
    }
}
void system_input(void){
#ifdef WATCH206_DAILY
    wrist_lit=false;
#endif
    if(watch_asleep())return;
    last_input=svc_mono_ms();quiet=false;power_plan();
}
#ifdef WATCH206_DAILY
// A touch takes ownership of the display. Never dismiss an alert or app.
void system_wrist(bool raised){
    if(charging || alert_active() || alert_exiting())return;
    if(raised){
        if(!raise_enabled || opt.dnd || opt.saver || !watch_asleep())return;
        watch_sleep(false);
        wrist_lit=true;
    }else{
        bool automatic=wrist_lit;
        wrist_lit=false;
        if(!automatic || !lower_enabled || !opt.timeout || watch_asleep() ||
           watch_current()!=HOME || svc_mono_ms()-last_input<800)return;
        for(int i=0;i<4;i++)if(power_locked(locks[i].owner))return;
        watch_sleep(true);
    }
}
#endif
bool power_locked(unsigned owner){
    for(unsigned i=0;i<4;i++)if(owner && locks[i].owner==owner && locks[i].until>svc_mono_ms())return true;
    return false;
}
bool power_unlock(unsigned owner){
    for(unsigned i=0;i<4;i++)if(owner && locks[i].owner==owner){
        bool valid=power_locked(owner);
        locks[i].owner=0;power_plan();return valid;
    }
    return false;
}
bool power_lock(unsigned owner,unsigned milliseconds){
    if(!owner || !milliseconds || milliseconds>3600000)return false;
    power_plan();
    int slot=-1;
    for(int i=0;i<4;i++){
        if(locks[i].owner==owner){slot=i;break;}
        if(!locks[i].owner)slot=i;
    }
    if(slot<0)return false;
    locks[slot].owner=owner;locks[slot].until=svc_mono_ms()+milliseconds;
    if(watch_asleep())watch_sleep(false);
    power_plan();return true;
}
void power_charge(bool on){
    charging=on;
    if(on && watch_asleep())watch_sleep(false);
    if(!watch_asleep())system_input();
    else power_plan();
}
void power_aod(bool on){aod=on;power_plan();}
static void idle_tick(lv_timer_t *timer){
    (void)timer;
    if(!watch_asleep() && !charging){
        lv_indev_t *dev=lv_indev_get_next(NULL);
        if(lv_indev_active() || (dev && lv_indev_get_state(dev)==LV_INDEV_STATE_PRESSED)){
            system_input();return;
        }
        uint64_t elapsed=svc_mono_ms()-last_input;
        if(!quiet && !opt.saver && elapsed>=5000){quiet=true;power_note(WAKE_IDLE);}
        unsigned delay=system_effective_timeout();
        if(delay && elapsed>=delay*1000){
            bool held=false;
            for(int i=0;i<4;i++)held|=power_locked(locks[i].owner);
            if(!held){power_note(WAKE_TIMEOUT);watch_sleep(true);return;}
        }
    }
    power_plan();
}
void shell_dim(bool sleep){
    if(!shade)return;
    // With panel brightness control the full-screen shade stays transparent.
    perf_num(shade,LV_STYLE_BG_OPA,sleep || brightness_driver?0:(100-opt.brightness)*13/10);
    if(!sleep)apply_light();
    if(sleep){banner_clear();power_plan();}
    else system_input();
}
bool system_restore(uint32_t word){
    if((word>>16)!=0x5300 || (word&127)>100 || (word&127)<10 || ((word>>9)&3)>2)return false;
    opt.brightness=word&127;opt.timeout=(word>>7)&3;opt.theme=(word>>9)&3;
    opt.bt=word&2048;opt.dnd=word&4096;opt.saver=word&8192;
#ifdef WATCH206_DAILY
    // B14 saved 0x8000 in these two bits, enabling both gestures on upgrade.
    raise_enabled=!(word&0x4000);
    lower_enabled=(word&0x8000)!=0;
#endif
    notices_connect(opt.bt && data.demo);
    shell_dim(watch_asleep());
    if(root&&!watch_asleep())watch_show(watch_current());
    return true;
}
static void mark(void){
    if(!watch_asleep() && indicator){
        if(system_unread()&&!opt.dnd&&!notice_locked())lv_obj_remove_flag(indicator,LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(indicator,LV_OBJ_FLAG_HIDDEN);
    }
}
void shell_home(bool summary){
    indicator=summary?NULL:box(root,201,watch_face()==1?226:9,8,8,4,0xff775c);
    mark();
}
void shell_notices_changed(bool invalidate){
    arrival_changed(invalidate);
    if(!watch_asleep() && watch_current()==HOME && (!alert_active() || notice_locked() || invalidate)){
        if(indicator)mark();else face_notices_changed(true);
    }
}
#ifdef WATCH206_MUSIC
#include <stdatomic.h>
enum { STORE_VOLUME=22, SPEAKER_ICON=500 };
static atomic_uint master_volume=35;
unsigned system_volume(void){return atomic_load(&master_volume);}
#endif
void shell_init(void){
    uint8_t ambient_pref=0;
    if(svc_read(29,&ambient_pref,1)==1 && ambient_pref==1)aod=true;
#ifdef WATCH206_MUSIC
    uint8_t v;
    if(svc_read(STORE_VOLUME,&v,sizeof v)==sizeof v && v<=100)atomic_store(&master_volume,v);
#endif
    load_deck();
    battery_monitor_screen(svc_mono_ms(),!watch_asleep(),false);
    idle=lv_timer_create(idle_tick,15000,NULL);lv_timer_pause(idle);
    shade=box(lv_layer_top(),0,0,W,H,0,0);
    shell_dim(false);
    if(data.demo)notices_connect(opt.bt);
}
// All symbols originate as LVGL strokes, independent of installed fonts.
static void stroke(lv_layer_t *l,int x,int y,int u,int v,int w,unsigned color){
    lv_draw_line_dsc_t d;lv_draw_line_dsc_init(&d);
    d.p1.x=x;d.p1.y=y;d.p2.x=u;d.p2.y=v;d.width=w;d.color=C(color);
    d.opa=l->opa;d.round_start=d.round_end=1;lv_draw_line(l,&d);
}
static void icon_arc(lv_layer_t *l,int x,int y,int radius,int start,int end,int width,unsigned color){
    lv_draw_arc_dsc_t d;lv_draw_arc_dsc_init(&d);
    d.center.x=x;d.center.y=y;d.radius=radius;d.width=width;
    d.start_angle=start;d.end_angle=end;d.color=C(color);d.opa=l->opa;d.rounded=1;
    lv_draw_arc(l,&d);
}
static void symbol(lv_event_t *e){
    lv_area_t a;lv_obj_t *o=lv_event_get_target_obj(e);lv_obj_get_coords(o,&a);
    lv_layer_t *layer=lv_event_get_layer(e);
    lv_color32_t wash=layer->recolor;
    lv_color_t ink=lv_obj_get_style_text_color(o,0);
    if(wash.alpha)ink=lv_color_mix(lv_color_make(wash.red,wash.green,wash.blue),ink,wash.alpha);
    int id=(int)(intptr_t)lv_event_get_user_data(e),x=a.x1+17,y=a.y1+17;
    draw_glyph(layer,x,y,id,lv_color_to_u32(ink)&0xffffff);
}
#if defined(WATCH206_SMOOTH) && LV_DRAW_SW_SUPPORT_A8
#include "launch_mask.inc"
static void tint_glyph(lv_layer_t *l,int x,int y,int dx,int dy,unsigned col,const lv_image_dsc_t *src,int scale){
    if(scale!=LV_SCALE_NONE && lift_mask(src,dx,dy,scale)){
        dx=dy=-LIFT_SIZE/2;
        src=&lift.image;
    }
    lv_area_t r={x+dx,y+dy,x+dx+src->header.w-1,y+dy+src->header.h-1};
    const lv_area_t *clip=&l->_clip_area;
    if(r.x2<clip->x1 || r.y2<clip->y1 || r.x1>clip->x2 || r.y1>clip->y2)return;
    lv_draw_image_dsc_t draw;lv_draw_image_dsc_init(&draw);
    draw.opa=l->opa;draw.src=src;draw.recolor=C(col);lv_draw_image(l,&draw,&r);
}
#else
void release_launch_glyph(void){}
#endif
void draw_glyph(lv_layer_t *l,int x,int y,int id,unsigned col){
    draw_launch_glyph(l,x,y,id,col,LV_SCALE_NONE);
}
void draw_launch_glyph(lv_layer_t *l,int x,int y,int id,unsigned col,int scale){
#if defined(WATCH206_SMOOTH) && LV_DRAW_SW_SUPPORT_A8
    // The same icon can appear in many different DMA strips per gesture.
    // Tint its precomputed coverage in one draw task. Dynamic symbols (e.g.
    // speaker volume) and builds without A8 keep the vector path below.
    if(id==NOTICE_CALENDAR+100)id=MONTH_VIEW;
#define GLYPH(dx,dy,width,height,pitch) do{ \
    static const lv_image_dsc_t image={ \
        .header={.magic=LV_IMAGE_HEADER_MAGIC,.cf=LV_COLOR_FORMAT_A8, \
                 .w=(width),.h=(height),.stride=(pitch)}, \
        .data_size=sizeof alpha,.data=alpha}; \
    tint_glyph(l,x,y,dx,dy,col,&image,scale); \
    return; \
}while(0)
    switch(id){
#include "glyph_masks.inc"
    }
#undef GLYPH
#else
    (void)scale;
#endif
    glyph_strokes(l,x,y,id,col);
}
void glyph_strokes(lv_layer_t *l,int x,int y,int id,unsigned col){
    #define L(x1,y1,x2,y2) stroke(l,x+(x1),y+(y1),x+(x2),y+(y2),3,col)
    #define R(r,b,t,w) icon_arc(l,x,y,r,b,t,w,col)
    switch(id){
#ifdef WATCH206_MUSIC
    case SPEAKER_ICON:
        L(-14,-4,-9,-4);L(-9,-4,-2,-11);L(-2,-11,-2,11);
        L(-2,11,-9,4);L(-9,4,-14,4);L(-14,4,-14,-4);
        if(system_volume()){
            R(7,310,50,3);if(system_volume()>50)R(13,310,50,3);
        }else{L(5,-4,13,4);L(5,4,13,-4);}
        break;
    case TRANSFER:
        L(-7,13,-7,-13);L(-14,-6,-7,-13);L(-7,-13,0,-6);
        L(7,-13,7,13);L(0,6,7,13);L(7,13,14,6);break;
    case MUSIC:
        L(-6,8,-6,-9);L(-6,-9,11,-13);L(-6,-6,11,-10);L(11,-12,11,5);
        stroke(l,x-11,y+10,x-8,y+9,7,col);stroke(l,x+6,y+7,x+9,y+6,7,col);break;
#endif
    case WIFI:y+=6;R(16,220,320,3);R(10,220,320,3);R(4,220,320,3);L(0,2,0,3);break;
    case SUN:R(7,0,360,3);L(-11,-11,-8,-8);L(8,8,11,11);L(-11,11,-8,8);L(8,-8,11,-11);L(-14,0,-11,0);L(11,0,14,0);L(0,-14,0,-11);L(0,11,0,14);break;
    case TEMP:L(-3,-12,3,-12);L(-3,-12,-3,5);L(3,-12,3,5);L(-3,5,-5,9);L(3,5,5,9);L(-5,9,-2,13);L(5,9,2,13);L(-2,13,2,13);L(0,0,0,9);break;
    case RAIN:L(-5,8,-7,12);L(4,8,2,12); /* fall through */
    case CLOUD:R(10,180,360,3);L(-10,0,-13,5);L(-13,5,13,5);L(13,5,10,0);break;
    case CHECKMARK:L(-10,0,-3,8);L(-3,8,11,-9);break;
    case TRASH:L(-12,-9,12,-9);L(-4,-13,4,-13);L(-9,-5,-8,11);L(-8,11,8,11);L(8,11,9,-5);break;
    case MANAGE:L(-12,-7,12,-7);L(-12,0,12,0);L(-12,7,12,7);break;
    case RADIO:
        // A 21 px sign, matching Wi-Fi. Leave the two small counters open.
        stroke(l,x-7,y-6,x+7,y+5,2,col);
        stroke(l,x+7,y+5,x,y+9,2,col);
        L(0,9,0,-9);
        stroke(l,x,y-9,x+7,y-5,2,col);
        stroke(l,x+7,y-5,x-7,y+6,2,col);
        break;
    case DND:R(14,5,265,3);L(-1,-12,-2,-6);L(-2,-6,0,-1);L(0,-1,6,2);L(6,2,12,1);break;
    case SAVE_POWER:x--;L(3,-13,-9,2);L(-9,2,2,2);L(2,2,-2,13);L(-2,13,10,-2);L(10,-2,-1,-2);L(-1,-2,3,-13);break;
    case PRIVACY:L(-11,-10,0,-14);L(0,-14,11,-10);L(11,-10,10,3);L(10,3,6,9);L(6,9,0,13);L(0,13,-6,9);L(-6,9,-10,3);L(-10,3,-11,-10);L(-4,-1,-1,3);L(-1,3,5,-4);break;
    case PICKER:
        R(13,0,360,3);L(0,-7,0,0);L(0,0,-5,3);
        L(-5,-15,5,-15);L(-5,15,5,15);break;
    case SETTINGS:case THEME:
        R(10,0,360,3);
        for(int i=0;i<360;i+=45){
            int dx=lv_trigo_sin(i),dy=lv_trigo_sin(i+90);
            stroke(l,x+dx*11/32768,y+dy*11/32768,x+dx*14/32768,y+dy*14/32768,id==THEME?2:4,col);
        }break;
    case INBOX:R(11,180,360,3);L(-10,0,-12,7);L(10,0,12,7);L(-12,7,12,7);L(-2,12,2,12);break;
    case ACTIVITY:L(-10,3,-10,10);L(-3,-5,-3,10);L(4,-11,4,10);L(11,-3,11,10);break;
    case ENERGY:L(-14,-8,10,-8);L(10,-8,10,8);L(10,8,-14,8);L(-14,8,-14,-8);
        L(14,-3,14,3);L(-9,-3,-9,3);L(-4,-3,-4,3);L(1,-3,1,3);break;
    case POMODORO:R(13,0,360,3);L(-5,-14,0,-10);L(0,-10,6,-15);L(-6,-4,-8,1);break;
    case STOPWATCH:R(12,0,360,3);L(0,-6,0,0);L(-4,-15,4,-15);L(10,-9,13,-12);break;
    case ALARMS:R(12,0,360,3);L(-14,-9,-8,-14);L(8,-14,14,-9);L(0,-6,0,0);L(0,0,5,3);L(-7,10,-10,14);L(7,10,10,14);break;
    case TIMER:R(13,0,360,3);L(0,-7,0,0);L(0,0,5,4);break;
    case MOTION:L(-11,-9,0,0);L(0,0,-11,9);L(0,-9,11,0);L(11,0,0,9);break;
    case BACK:L(4,-9,-5,0);L(-5,0,4,9);break;
    case MONTH_VIEW:case NOTICE_CALENDAR+100: L(-11,-8,11,-8);L(-11,-8,-11,11);L(11,-8,11,11);L(-11,11,11,11);L(-11,-2,11,-2);L(-6,-12,-6,-6);L(6,-12,6,-6);break;
    case NOTICE_PHONE+100:R(13,130,445,3);L(-7,9,-11,13);L(-11,13,-9,6);L(-4,-2,4,-2);L(-4,3,1,3);break;
    default:L(-11,-8,-3,0);L(-3,0,-11,8);L(1,8,11,8);break;
    }
    #undef L
    #undef R
}
void glyph(lv_obj_t *p,int x,int y,int id,unsigned color){
    lv_obj_t *o=box(p,x,y,35,35,0,0);
    lv_obj_set_style_bg_opa(o,0,0);lv_obj_set_style_text_color(o,C(color),0);
    lv_obj_add_event_cb(o,symbol,LV_EVENT_DRAW_MAIN,(void*)(intptr_t)id);
}
lv_obj_t *ui_surface(lv_obj_t *parent,int x,int y,int w,int h,int radius,
                     unsigned background,int action,bool bright){
    lv_obj_t *o=box(parent,x,y,w,h,radius,background);
    tap(o,action);
    if(bright)lv_obj_set_style_bg_color(o,lv_color_mix(C(WHITE),C(background),72),LV_STATE_PRESSED);
    return o;
}
lv_obj_t *ui_line(lv_obj_t *parent,int x,int y,int width,const lv_font_t *font,
                  unsigned color,const char *text,lv_text_align_t align){
    lv_obj_t *line=label(parent,x,y,width,font,color,"");
    lv_obj_set_style_text_align(line,align,0);
    lv_label_set_long_mode(line,LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_size(line,width,font->line_height);
    lv_label_set_text(line,text);
    return line;
}
void ui_header(const char *text){
    ui_line(root,72,49,266,UI_BODY,WHITE,text,LV_TEXT_ALIGN_CENTER);
}
static int32_t motion_path(const lv_anim_t *a){
    return motion_sample(a->start_value,a->end_value,a->act_time,a->duration,
                         (int)(intptr_t)lv_anim_get_user_data(a));
}
int motion_duration(int ms){
    return LV_MAX(1,system_saver()?ms*3/4:ms);
}
void animate_from(void *obj,lv_anim_exec_xcb_t cb,int start,int end,int ms,
                  int tangent,lv_anim_completed_cb_t done){
    lv_anim_t a;lv_anim_init(&a);
    lv_anim_set_var(&a,obj);lv_anim_set_exec_cb(&a,cb);
    lv_anim_set_values(&a,start,end);lv_anim_set_duration(&a,motion_duration(ms));
    lv_anim_set_user_data(&a,(void*)(intptr_t)tangent);
    lv_anim_set_path_cb(&a,motion_path);lv_anim_set_completed_cb(&a,done);
    // LVGL replaces an existing animation for the same object and callback.
    if(!lv_anim_start(&a)){cb(obj,end);if(done)done(&a);}
}
void animate_ui(void *obj,lv_anim_exec_xcb_t cb,int start,int end,int ms){
    if(start==end){lv_anim_delete(obj,cb);cb(obj,end);return;}
    animate_from(obj,cb,start,end,ms,(end-start)*5/4,NULL);
}
#include "deck.inc"
#include "inbox.inc"

// A prepared neighbour uses its own status bar. Reattach the existing
// face's bar on a direct slide back, including any radio updates in between.
static status_bar parked_status;
void shell_park_home(void){parked_status=live_status;}
void shell_sync_home_notices(void){
    if(indicator)mark();else face_notices_changed(false);
}
void shell_sync_home_status(unsigned mask){refresh_status(&parked_status,mask);}
void shell_resume_home(void){
    live_status=parked_status;
    status_update(POWER);
    seen=notice_arrival();
#ifdef WATCH206_MQTT
    mq_home_hint();
#endif
}
