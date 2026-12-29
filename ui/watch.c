#include "internal.h"
#include "chrono.h"
#include "alarms.h"
#include "focus.h"

unsigned watch_transition_ms=300;
watch_data data;
lv_obj_t *root;
static watch_page current;
static const app *active;
static lv_timer_t *alarm;
static unsigned interests, updates, timer_events;
static bool asleep, running, queued;
static uint32_t remaining=1500000;
static unsigned duration=1500;
static uint64_t started;
static int pending;
static watch_page parent_page[PAGE_COUNT];

static uint32_t time_left(void) {
    if(!running) return remaining;
    uint64_t elapsed=svc_mono_ms()-started;
    return elapsed>=remaining ? 0 : remaining-elapsed;
}
int watch_seconds(void){return (int)((time_left()+999)/1000);}
bool watch_running(void){return running && time_left()!=0;}
watch_page watch_current(void){return current;}
bool watch_asleep(void){return asleep;}
bool watch_needs_seconds(void){return (interests&SECOND)!=0;}
unsigned watch_updates(void){return updates;}
unsigned watch_timer_events(void){return timer_events;}
void subscribe(unsigned mask){interests=mask;}

static void deliver(unsigned mask){
    if(active && active->update && (interests&mask)){
        updates++;
        active->update(interests&mask);
    }
}
// One service timer. Only visible countdown consumers need second boundaries.
static void schedule(void){
    lv_timer_pause(alarm);
    if(!running) return;
    uint32_t ms=time_left();
    if(ms && (interests&COUNTDOWN)) ms=(ms-1)%1000+1;
    lv_timer_set_period(alarm,ms?ms:1);
    lv_timer_reset(alarm);
    lv_timer_resume(alarm);
}
bool watch_timer_checkpoint(void){
    uint32_t left=time_left();
    return svc_timer_save(duration,left,running && left);
}
static void completed(void){
    running=false;remaining=0;
    watch_timer_checkpoint();
    alert_show(false);
    shell_notify(NOTICE_TIMER);
    svc_publish(EVENT_TIMER,duration);
}
bool watch_timer_restore(void){
    bool expired;
    if(!svc_timer_load(&duration,&remaining,&running,&expired))return false;
    started=svc_mono_ms();
    if(expired)completed();
    deliver(COUNTDOWN);schedule();return true;
}
unsigned watch_timer_duration(void){return duration;}
bool watch_timer_set(unsigned seconds){
    if(!seconds || seconds>86399)return false;
    running=false;duration=seconds;remaining=seconds*1000;
    watch_timer_checkpoint();
    deliver(COUNTDOWN);schedule();return true;
}
static void deadline(lv_timer_t *t){
    (void)t;
    timer_events++;
    if(asleep)power_note(WAKE_COUNTDOWN);
    if(!time_left())completed();
    deliver(COUNTDOWN);
    schedule();
}
static void timer_action(int action){
    bool was_running=watch_running();
    remaining=time_left();
    if(action==RESET || !remaining)remaining=duration*1000;
    running=action==TOGGLE && !was_running;
    started=svc_mono_ms();
    watch_timer_checkpoint();
    deliver(COUNTDOWN);
    schedule();
}
void watch_bridge_changed(void){
    data.done=bridge_state()==BR_DONE;
    data.quota=bridge_quota();
    deliver(TASK);
}
void watch_update(const watch_data *d){
    unsigned changed=0;
    if(d->minute!=data.minute || d->hour!=data.hour || d->weekday!=data.weekday ||
       d->day!=data.day || d->month!=data.month)changed|=MINUTE;
    if(d->second!=data.second)changed|=SECOND;
    if(d->goal!=data.goal || d->steps!=data.steps)changed|=STEPS;
    if(d->battery!=data.battery)changed|=POWER;
    int quota=d->quota<0?-1:bridge_quota();
#ifdef WATCH206_MQTT
    // The board sampler does not own the MQTT quota.
    if(!d->demo)quota=bridge_quota();
#endif
    if(quota!=data.quota)changed|=TASK;
    // A legacy sample can mask the quota but cannot supply bridge values.
    bool low=data.battery>15 && data.battery<=100 && d->battery<=15;
    data=*d;data.quota=quota;data.done=bridge_state()==BR_DONE;
    if(changed&MINUTE)svc_publish(EVENT_MINUTE,0);
    deliver(changed);status_update(changed);if(low)low_banner();
}
// Cancellation survives a return to the starting point until the next press.
static struct {
    lv_point_t anchor;
    bool tracking, cancelled, horizontal, scrolling;
    int x,y,last_x,speed;
    uint32_t tick;
    bool edge,blocked,grid_top;
    int home; // signed displacement along the locked axis
} drag;
enum { HOME_EDGE=20, HOME_TRAVEL=80 };
static lv_dir_t entering;
bool gesture_navigating(void){return drag.home || drag.edge;}
bool gesture_cancelled(void){return drag.cancelled;}
void gesture_block(void){drag.blocked=drag.cancelled=true;}
static lv_obj_t *under;
static watch_page under_page;
static bool returning,push_same,pop_same;
void push_detail(watch_page page){push_same=true;watch_show(page);}
void pop_detail(void){pop_same=true;watch_show(current);}
static void make_root(void);
// Retain at most two frozen ancestors. No framebuffer snapshots or off-screen timers.
static lv_obj_t *ancestor;
static watch_page ancestor_page;
static void clear_under(void){
    if(under)lv_obj_delete(under);
    if(ancestor)lv_obj_delete(ancestor);
    under=ancestor=NULL;
}
void invalidate_history(void){
    if(ancestor && ancestor_page==HOME){lv_obj_delete(ancestor);ancestor=NULL;}
    if(under && under_page==HOME)clear_under();
}
static void freeze_tree(lv_obj_t *obj){
    lv_anim_delete(obj,NULL);
    for(unsigned i=0;i<lv_obj_get_child_count(obj);i++)freeze_tree(lv_obj_get_child(obj,i));
}
static void offset_page(void *page,int32_t percent){
    lv_obj_set_pos(page,drag.x*percent/100,drag.y*percent/100);
}
static void stop_motion(void){
    lv_anim_delete(root,offset_page);
    drag.x=drag.y=0;
    lv_obj_set_pos(root,0,0);
    if(under)lv_obj_add_flag(under,LV_OBJ_FLAG_HIDDEN);
    if(ancestor)lv_obj_add_flag(ancestor,LV_OBJ_FLAG_HIDDEN);
}
static void settle(int x,int y){
    if(!x && !y)return;
    drag.x=x;drag.y=y;
    lv_anim_t anim;lv_anim_init(&anim);
    lv_anim_set_var(&anim,root);
    lv_anim_set_exec_cb(&anim,offset_page);
    lv_anim_set_values(&anim,100,0);
    lv_anim_set_duration(&anim,returning?200:watch_transition_ms);
    lv_anim_set_path_cb(&anim,lv_anim_path_ease_out);
    lv_anim_start(&anim);
}
static void unmount(void){
    if(drag.tracking)drag.cancelled=true;
    drag.tracking=false;
    entering=LV_DIR_NONE;
    stop_motion();
    pending=-1;
    if(!active)return;
    if(active->hide)active->hide();
    interests=0;
    if(active->destroy)active->destroy();
    active=NULL;

}
void watch_show(watch_page page){
    if(active && alert_active())return;
#ifdef WATCH206_MUSIC
    if(page==MUSIC && transfer_active())page=TRANSFER;
#endif
    if(asleep || (unsigned)page>=PAGE_COUNT || !registry[page].create)return;
    if(page==PICKER && current!=PICKER && current!=EDITOR && current!=INBOX)face_begin();
    watch_page from=current;
    lv_dir_t dir=entering;
    if(from!=page &&
#ifdef WATCH206_MQTT
       !(from==SETTINGS && page==CODEX) &&
#endif
       (from==HOME || from==LAUNCHER || from==CONTROL || from==CARDS || from==SETTINGS)
       && page!=HOME && page!=EDITOR && page!=LAUNCHER && page!=CONTROL && page!=CARDS)
        parent_page[page]=from;
    if(from==INBOX && page!=ALARMS && page!=INBOX)alarms_forget();
    if(page==EDITOR && from==PICKER)parent_page[EDITOR]=PICKER;
    if(page==INBOX && from!=INBOX){
        parent_page[INBOX]=from;
        if(from==ALARMS)alarms_bookmark();
    }
    bool keep=active && page!=HOME && (push_same || (from!=page && parent_page[page]==from && from!=INBOX)) && !alert_active();
    bool pop=pop_same || from!=page;
    bool nested=push_same;
    push_same=pop_same=false;
    shell_leave(page);
    unmount();
    if(keep){
        if(ancestor)lv_obj_delete(ancestor);
        ancestor=under;ancestor_page=under_page;
        if(ancestor)lv_obj_add_flag(ancestor,LV_OBJ_FLAG_HIDDEN);
        freeze_tree(root);under=root;under_page=from;
        lv_obj_add_flag(under,LV_OBJ_FLAG_HIDDEN);make_root();
    }else{
        lv_obj_clean(root);
        if(page==HOME)clear_under();
        else if(pop && under && under_page==page){
            lv_obj_delete(under);under=ancestor;under_page=ancestor_page;ancestor=NULL;
        }else if(from!=page)clear_under();
    }
    current=page;
    active=&registry[page];
    subscribe(active->events);
    active->create();
    deliver(ALL);
    lv_obj_update_layout(root);
    shell_intro(from,page);
    if(page!=HOME){
        // Keep native lists and buttons out of the home gesture strip.
        lv_obj_t *strip=lv_obj_create(root);
        lv_obj_remove_style_all(strip);
        lv_obj_set_size(strip,W,HOME_EDGE);lv_obj_set_pos(strip,0,H-HOME_EDGE);
        lv_obj_remove_flag(strip,LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_flag(strip,LV_OBJ_FLAG_CLICKABLE|LV_OBJ_FLAG_PRESS_LOCK|LV_OBJ_FLAG_EVENT_BUBBLE);
    }
    alert_mount();
    if(dir==LV_DIR_NONE && (from!=page || nested) && !returning && page!=HOME && !alert_active())settle(40,0);
    if(dir!=LV_DIR_NONE && !returning)
        settle(dir==LV_DIR_LEFT?80:dir==LV_DIR_RIGHT?-80:0,
               dir==LV_DIR_TOP?80:dir==LV_DIR_BOTTOM?-80:0);
    returning=false;
    schedule();
}
void watch_sleep(bool sleep){
    if(sleep && alert_exiting())return;
    if(asleep==sleep)return;
    asleep=sleep;
    if(sleep){
        if(current==ALARMS && alert_active())alarms_bookmark();
        else if(!alert_active())alarms_forget();
        shell_leave(HOME);unmount();lv_obj_clean(root);clear_under();
        shell_dim(true);
        if(current==MESSAGE || current==CONFIRM)current=INBOX;
        schedule();
    }
    else {power_note(WAKE_INPUT);shell_dim(false);watch_show(alert_active()?current:HOME);}
}
void watch_back(void){
    if(asleep)watch_sleep(false);
    else if(alert_active())return;
#ifdef WATCH206_MQTT
    else if(mq_back())return;
#endif
    else if(settings_back())return;
#ifdef WATCH206_MUSIC
    else if(current==MUSIC && music_back())return;
#endif
    else if(current==ALARMS && alarm_edit_back())return;
    else if(current==PICKER && picker_back())return;
    else if(current==EDITOR)face_action(CANCEL);
    else if(current==MESSAGE||current==CONFIRM)watch_show(INBOX);

    else watch_show(parent_page[current]);
}
void shell_open_app(watch_page page){
    // Mount the actual current grid once, without painting an intermediate frame.
    watch_show(LAUNCHER);
    watch_show(page);
}
static void dispatch(void *unused){
    (void)unused;
    queued=false;
    int action=pending;pending=-1;
    if(action<0||asleep)return;
    if(alert_active() && action!=ALERT_OK && action!=ALERT_END)return;
#ifdef WATCH206_MUSIC
    if(current==TRANSFER && action>=WF_LAN && action<=WF_STOP){transfer_action(action);return;}
    if(current==MUSIC && action>=MUSIC_ACTION && action<MUSIC_ACTION_END){music_action(action);return;}
#endif
    if(action>=200 && action<240)chrono_action(action);
    else if(action>=240 && action<280)alarms_action(action);
    else if(action>=280 && action<320)focus_action(action);
    else if(action==TASK_NEXT || action==TASK_PREV){if(current==CODEX)bridge_select(action==TASK_NEXT?1:-1);}
    else if(action>=RADIO)shell_command(action);
    else if(action<PAGE_COUNT)watch_show((watch_page)action);
    else if(action==TOGGLE||action==RESET)timer_action(action);
    else if(action==BACK)watch_back();
    else face_action(action);
}
void request(int action){
    if(asleep || (alert_active() && action!=ALERT_OK && action!=ALERT_END))return;
    if(action==INBOX && queued && pending>=ROW_FIRST)return;
    pending=action;
    if(!queued)queued=lv_async_call(dispatch,NULL)==LV_RESULT_OK;
}
#ifdef WATCH206_WIRELESS
void wireless_refresh_page(void){
    // A driver update must not overwrite a pending touch or navigation.
    if(!queued)request(current);
}
#endif
static int swipe_action(lv_dir_t dir){
    if(current==PICKER && (dir==LV_DIR_LEFT||dir==LV_DIR_RIGHT))
        return dir==LV_DIR_LEFT?NEXT:PREV;
    if(current==HOME){
        if(dir==LV_DIR_TOP)return LAUNCHER;
        if(dir==LV_DIR_BOTTOM)return CONTROL;
        if(dir==LV_DIR_LEFT)return CARDS;
        if(dir==LV_DIR_RIGHT)return INBOX;
    }
    return -1;
}
static void finish_back(lv_anim_t *a){
    (void)a;
    if(returning && !asleep && !alert_active())request(drag.home?HOME:BACK);
}
static void complete_edge(void){
    lv_anim_t a;lv_anim_init(&a);
    lv_anim_set_var(&a,root);lv_anim_set_exec_cb(&a,offset_page);
    bool horizontal=drag.horizontal;
    int start=LV_ABS(horizontal?drag.x:drag.y),extent=horizontal?W:H;
    if(horizontal)drag.x=drag.edge?W:drag.home*W;
    else drag.y=drag.home*H;
    lv_anim_set_values(&a,start*100/extent,100);
    lv_anim_set_path_cb(&a,lv_anim_path_ease_out);
    lv_anim_set_duration(&a,LV_MAX(50,200*(extent-start)/extent));
    lv_anim_set_completed_cb(&a,finish_back);lv_anim_start(&a);
}
static void gestures(lv_event_t *e){
    lv_indev_t *in=lv_indev_active();
    if(asleep || !in || alert_active())return;
    lv_event_code_t code=lv_event_get_code(e);
    lv_point_t pt;
    lv_indev_get_point(in,&pt);
    if(code==LV_EVENT_PRESSED){
        system_input();
        returning=false;stop_motion();
        drag.blocked=drag.edge=false;drag.home=0;
        drag.last_x=pt.x;drag.tick=lv_tick_get();drag.speed=0;
        drag.anchor=pt;
#ifdef WATCH206_MUSIC
        if(current==LAUNCHER)drag.grid_top=launcher_begin();
#endif
        drag.tracking=true;
        drag.cancelled=drag.scrolling=false;
        return;
    }
    if(!drag.tracking || drag.blocked)return;
    if(code==LV_EVENT_PRESS_LOST){
        drag.tracking=false;
        drag.cancelled=true;
        stop_motion();
        return;
    }
    int dx=pt.x-drag.anchor.x,dy=pt.y-drag.anchor.y;
    if(!drag.cancelled && LV_MAX(LV_ABS(dx),LV_ABS(dy))>=12){
        drag.cancelled=true;
        drag.horizontal=LV_ABS(dx)>LV_ABS(dy);
        drag.tick=lv_tick_get()-32;
        drag.edge=current!=HOME && drag.anchor.x<20 && drag.horizontal && dx>0;
        // Corner priority follows the initial axis. A list never changes
        // ownership halfway through a drag.
        if(current!=HOME && !drag.edge){
            if(drag.horizontal){
                if(current==INBOX && dx<0)drag.home=-1;
                if(current==CARDS && dx>0)drag.home=1;
            }else if(LV_ABS(dy)>LV_ABS(dx)){
                if(current==LAUNCHER){
#ifdef WATCH206_MUSIC
                    if(dy>0 && drag.grid_top)drag.home=1;
#else
                    if(dy>0)drag.home=1;
                    if(dy<0 && drag.anchor.y>=H-HOME_EDGE)drag.home=-1;
#endif
                }else if(dy<0 && (drag.anchor.y>=H-HOME_EDGE || current==CONTROL))drag.home=-1;
            }
        }
        if(drag.home && ancestor && ancestor_page==HOME)lv_obj_remove_flag(ancestor,LV_OBJ_FLAG_HIDDEN);
        if(drag.home && under && under_page==HOME)
            lv_obj_remove_flag(under,LV_OBJ_FLAG_HIDDEN);
        if(drag.edge && under && (under_page==parent_page[current] || under_page==current || (current==EDITOR && under_page==PICKER)))lv_obj_remove_flag(under,LV_OBJ_FLAG_HIDDEN);
    }
    if(lv_indev_get_scroll_obj(in))drag.scrolling=true;
    if(code==LV_EVENT_RELEASED)drag.tracking=false;
    if(!drag.cancelled)return;
#ifdef WATCH206_MUSIC
    if(current==LAUNCHER && !drag.horizontal && !drag.home){
        launcher_scroll(dy,code==LV_EVENT_RELEASED);
        return;
    }
#endif
    if(drag.home){
        int cross=drag.horizontal?dy:dx;
        int distance=LV_CLAMP(0,drag.home*(drag.horizontal?dx:dy),drag.horizontal?W:H);
        drag.x=drag.horizontal?distance*drag.home:0;
        drag.y=drag.horizontal?0:distance*drag.home;
        offset_page(root,100);
        if(code==LV_EVENT_RELEASED){
            returning=true;
            if(distance>=HOME_TRAVEL && distance>LV_ABS(cross) && !drag.scrolling)complete_edge();
            else {settle(drag.x,drag.y);returning=false;}
        }
        return;
    }
    if(drag.edge){
        unsigned dt=lv_tick_elaps(drag.tick);
        if(dt && (drag.last_x!=pt.x || dt>65)){
            drag.speed=(pt.x-drag.last_x)*1000/(int)dt;drag.tick=lv_tick_get();drag.last_x=pt.x;
        }
        drag.x=LV_CLAMP(0,dx,W);offset_page(root,100);
        if(code==LV_EVENT_RELEASED){
            returning=true;
            if(dx>=137 || (dx>=62 && drag.speed>=700))complete_edge();
            else {settle(drag.x,0);returning=false;}
        }
        return;
    }
    int travel=drag.horizontal?dx:dy;
    int cross=drag.horizontal?dy:dx;
    lv_dir_t dir=drag.horizontal?(dx>0?LV_DIR_RIGHT:LV_DIR_LEFT)
                                :(dy>0?LV_DIR_BOTTOM:LV_DIR_TOP);
    int action=drag.scrolling || LV_ABS(travel)<=LV_ABS(cross)?-1:swipe_action(dir);
    if(code==LV_EVENT_RELEASED){
        if(action>=0 && LV_ABS(travel)>54){
            entering=dir;
            request(action);
        }else settle(drag.x,drag.y);
        return;
    }

    int delta=action<0?0:LV_CLAMP(-66,travel/2,66);
    drag.x=drag.horizontal?delta:0;
    drag.y=drag.horizontal?0:delta;
    offset_page(root,100);
}
static void make_root(void){
    root=lv_obj_create(lv_screen_active());
    lv_obj_remove_style_all(root);
    lv_obj_set_size(root,W,H);
    lv_obj_remove_flag(root,LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(root,C(0x000000),0);
    lv_obj_set_style_bg_opa(root,LV_OPA_COVER,0);
    lv_obj_add_event_cb(root,gestures,LV_EVENT_PRESSED,NULL);
    lv_obj_add_event_cb(root,gestures,LV_EVENT_PRESSING,NULL);
    lv_obj_add_event_cb(root,gestures,LV_EVENT_RELEASED,NULL);
    lv_obj_add_event_cb(root,gestures,LV_EVENT_PRESS_LOST,NULL);
}
#include "alerts.inc"
void watch_init(const watch_data *d){
    data=*d;data.done=false;data.quota=-1;
    lv_obj_set_style_bg_color(lv_screen_active(),C(0),0);
    lv_obj_remove_flag(lv_screen_active(),LV_OBJ_FLAG_SCROLLABLE);
    make_root();
    alarm=lv_timer_create(deadline,1000,NULL);
    lv_indev_t *dev=lv_indev_get_next(NULL);if(dev)lv_indev_set_long_press_time(dev,500);
    shell_init();
    chrono_init();
    alarms_init();
    focus_init();
    watch_show(HOME);
}
