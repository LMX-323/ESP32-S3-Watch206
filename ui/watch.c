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
// A queued tap carries screen coordinates only. The originating object
// may have been removed before the asynchronous navigation runs.
static struct {
    lv_area_t tap,return_to;
    watch_page parent,child;
    bool queued,launch;
} origin;
static watch_page parent_page[PAGE_COUNT];
// The parked home still owns its bindings. The optional slide cache has
// no timers or subscriptions of its own.
static struct {
    bool valid;
    unsigned interests,changed,options,arrival,unread;
    uint64_t preferences;
} parked;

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
    if(parked.valid && mask!=ALL)parked.changed|=mask;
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
    lv_point_t anchor,last;
    bool tracking,cancelled,horizontal,scrolling;
    int offset,speed;
    uint32_t sampled,moved;
    bool edge,blocked,grid_top;
    int home;
} drag;
enum { HOME_EDGE=20, HOME_TRAVEL=80 };
static struct {
    lv_obj_t *home,*panel,*shield;
    bool near_only;
    watch_page page;
    int position,origin,sign,extent;
} slide;
bool gesture_navigating(void){
    return slide.shield || ((drag.home || drag.edge) && (drag.tracking || drag.offset));
}
bool gesture_cancelled(void){return drag.cancelled;}
void gesture_block(void){drag.blocked=drag.cancelled=true;}
static lv_obj_t *under;
static watch_page under_page;
static bool returning,push_same,pop_same;
void push_detail(watch_page page){push_same=true;watch_show(page);}
void pop_detail(void){pop_same=true;watch_show(current);}
static lv_obj_t *new_page(void);
static void cancel_slide(void);
static void slide_settle(bool open);
// Retain at most two frozen ancestors. No framebuffer snapshots or off-screen timers.
static lv_obj_t *ancestor;
static watch_page ancestor_page;
#include "page_reveal.inc"
static void forget_parked(void){
    if(!parked.valid)return;
    parked.valid=false;
    face_destroy();
}
static void clear_under(void){
    forget_parked();
    if(under)lv_obj_delete(under);
    if(ancestor)lv_obj_delete(ancestor);
    under=ancestor=NULL;
}
static void sync_home_notices(void){
    // Redact hidden text immediately too. A user can reveal a portion of
    // the parked face at any point without a second navigation callback.
    shell_sync_home_notices();
    parked.arrival=notice_arrival();
    parked.unread=system_unread();
}
void invalidate_history(void){
    if(slide.shield && (slide.home==under || slide.page==INBOX))cancel_slide();
    if(reveal_page.page)page_end(NULL);
    if(parked.valid){
        sync_home_notices();
        return;
    }
    if(ancestor && ancestor_page==HOME){lv_obj_delete(ancestor);ancestor=NULL;}
    if(under && under_page==HOME)clear_under();
}
static void freeze_tree(lv_obj_t *obj){
    if(lv_obj_has_flag(obj,LV_OBJ_FLAG_CLICKABLE))release_surface(obj);
    lv_anim_delete(obj,NULL);
    // Visible history must never intercept input during a transition.
    lv_obj_remove_flag(obj,LV_OBJ_FLAG_CLICKABLE);
    for(unsigned i=0;i<lv_obj_get_child_count(obj);i++)freeze_tree(lv_obj_get_child(obj,i));
}
static void sample_start(lv_point_t pt){
    drag.last=pt;drag.speed=0;
    drag.sampled=drag.moved=lv_tick_get();
}
static void sample_speed(lv_point_t pt){
    uint32_t now=lv_tick_get();
    int delta=drag.horizontal?pt.x-drag.last.x:pt.y-drag.last.y;
    if(now-drag.moved>75)drag.speed=0;
    if(delta){
        int dt=(int)(now-drag.sampled);
        int speed=LV_CLAMP(-3600,delta*1000/LV_MAX(8,dt),3600);
        drag.speed=drag.speed*speed<=0?speed:(drag.speed+2*speed)/3;
        drag.last=pt;drag.moved=now;
    }
    drag.sampled=now;
}
// Interpolate pixels directly. A held finger starts from rest and a flick
// carries momentum, capped to avoid passing the destination.
static void glide(void *obj,lv_anim_exec_xcb_t cb,int start,int target,int velocity,
                  lv_anim_completed_cb_t done){
    int distance=LV_ABS(target-start);
    int speed=target>start?velocity:-velocity;
    int ms=LV_MIN((int)watch_transition_ms,122+distance/2);
    if(speed>0)ms=LV_MIN(ms,96+distance*820/speed);
    int limit=speed>0?distance*3:LV_MIN(distance,96);
    int tangent=LV_CLAMP(-limit,velocity*motion_duration(ms)/1000,limit);
    animate_from(obj,cb,start,target,distance?ms:1,tangent,done);
}
#include "slide_cache.inc"
#include "slide_damage.inc"
enum { EDGE_LIGHT=12 };
static void edge_light(lv_event_t *e){
    if(!drag.edge || !drag.offset || lv_event_get_target_obj(e)!=root)return;
    lv_area_t a;lv_obj_get_coords(root,&a);
    a.x2=a.x1+EDGE_LIGHT-1;
    lv_layer_t *layer=lv_event_get_layer(e);
    if(layer->_clip_area.x1>a.x2 || layer->_clip_area.x2<a.x1)return;
    lv_draw_rect_dsc_t strip;lv_draw_rect_dsc_init(&strip);
    strip.bg_grad.dir=LV_GRAD_DIR_HOR;
    strip.bg_grad.stops[0].color=strip.bg_grad.stops[1].color=C(registry[current].color);
    strip.bg_grad.stops[0].opa=LV_MIN(55,drag.offset);
    lv_draw_rect(layer,&strip,&a);
}
static void offset_page(void *page,int32_t pixels){
    int old=drag.offset;
    if(pixels==old)return;
    // The stationary parent only changes where the moving page gives way.
    // Within the moving page, black margins still need no transmission.
    slide_damage dirty={0};
    lv_area_t area;lv_obj_get_coords(page,&area);
    damage_children(&dirty,page,area);
    drag.offset=pixels;
    lv_display_t *display=lv_obj_get_display(page);
    lv_display_enable_invalidation(display,false);
    slide_place(page,pixels);
    lv_display_enable_invalidation(display,true);
    lv_obj_get_coords(page,&area);
    damage_children(&dirty,page,area);
    if(drag.horizontal)
        damage_add(&dirty,(lv_area_t){LV_MIN(old,pixels),0,LV_MAX(old,pixels)+EDGE_LIGHT-1,H-1});
    else{
        int origin=drag.home<0?H:0;
        damage_add(&dirty,(lv_area_t){0,origin+LV_MIN(old,pixels),W-1,origin+LV_MAX(old,pixels)-1});
    }
    refresh_damage(&dirty);
}
static void stop_motion(void){
    cancel_slide();
    page_end(NULL);
    lv_anim_delete(root,offset_page);
    drag.offset=0;
    lv_obj_set_pos(root,0,0);
    if(under)lv_obj_add_flag(under,LV_OBJ_FLAG_HIDDEN);
    if(ancestor)lv_obj_add_flag(ancestor,LV_OBJ_FLAG_HIDDEN);
}
static void settle(void){
    if(drag.offset)glide(root,offset_page,drag.offset,0,drag.speed,NULL);
}
static void unmount(void){
    if(active && current==PICKER)picker_cancel();
    if(active && drag.tracking && !slide.shield && (current==LAUNCHER || current==CARDS))
        launcher_cancel();
    if(drag.tracking)drag.cancelled=true;
    drag.tracking=false;
    stop_motion();
    raster_leave();
    pending=-1;
    if(!active)return;
    if(active->hide)active->hide();
    interests=0;
    if(active->destroy && !(current==HOME && parked.valid))active->destroy();
    active=NULL;
}
static bool parked_compatible(void){
    // Only saver and theme can change the layout or its subscriptions.
    const unsigned rebuild=(1u<<13)|(3u<<9);
    return parked.valid && !((parked.options^system_options())&rebuild) &&
           parked.preferences==watch_preferences();
}
static void prepare_home(void){
    if(!parked.valid)return;
    if(parked.arrival!=notice_arrival() || parked.unread!=system_unread())sync_home_notices();
    if(!parked_compatible())return;
    unsigned changed=(parked.changed|(running?COUNTDOWN:0))&parked.interests;
    if(changed)face_update(changed);
    shell_sync_home_status(parked.changed|POWER);
    parked.changed=0;
}
static bool resume_home(void){
    if(!under || under_page!=HOME || !parked_compatible())return false;
    if(parked.arrival!=notice_arrival() || parked.unread!=system_unread())sync_home_notices();
    lv_obj_t *outgoing=root,*home=under;
    under=NULL;
    shell_leave(HOME);
    unmount();
    lv_obj_delete(outgoing);
    root=home;
    current=HOME;active=&registry[HOME];
    parked.valid=false;
    subscribe(parked.interests);
    shell_resume_home();
    deliver(parked.changed|(running?COUNTDOWN:0));
    schedule();
    return true;
}
static void mount_page(watch_page page,lv_obj_t *prepared,bool applying){
    if(active && alert_active())return;
#ifdef WATCH206_MUSIC
    if(page==MUSIC && transfer_active())page=TRANSFER;
#endif
    if(asleep || (unsigned)page>=PAGE_COUNT || !registry[page].create)return;
    if(returning && page==HOME && drag.offset && resume_home()){
        returning=false;
        return;
    }
    // The picker also owns the face editor and AOD preview bindings.
    // Drop the home bindings before those screens use them, or when the
    // history will be discarded. An app opened from the grid can keep them.
    if(parked.valid && (page==HOME || page==PICKER || page==EDITOR)){
        forget_parked();
        if(under && under_page==HOME)freeze_tree(under);
        else if(ancestor && ancestor_page==HOME)freeze_tree(ancestor);
    }
    if(page==PICKER && current!=PICKER && current!=EDITOR && current!=INBOX)face_begin();
    watch_page from=current;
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
    bool animate=active && !prepared && !returning && !alert_active();
    // Only an animated Apply needs the editor as a temporary backdrop.
    applying=applying && animate;
    bool keep=prepared || applying || (active && page!=HOME && (push_same || (from!=page && parent_page[page]==from && from!=INBOX)));
    bool pop=pop_same || from!=page;
    bool closing=animate && !keep && pop && under && under_page==page;
    bool shortcut=animate && keep && from==LAUNCHER && under && under_page==INBOX;
    bool shared_bar=from!=HOME && page!=HOME && !shortcut;
#ifdef WATCH206_MUSIC
    if((from==MUSIC || page==MUSIC) && music_fullscreen())shared_bar=false;
#endif
    int start=closing?1000:0;
    if(closing && reveal_page.page==root)start=reveal_page.progress;
    lv_area_t source={W-1,0,W-1,H-1};
    if((closing?page:from)==HOME){
        switch(closing?from:page){
        case LAUNCHER:source=(lv_area_t){0,H-1,W-1,H-1};break;
        case CONTROL:source=(lv_area_t){0,0,W-1,0};break;
        case INBOX:source=(lv_area_t){0,0,0,H-1};break;
        default:break;
        }
    }
    watch_page icon=PAGE_COUNT;
    if(applying){
        // The new face opens at the centre of the preview. The editor's
        // Save button has the same destination but a different focal point.
        source=from==PICKER?(lv_area_t){183,186,226,229}:(lv_area_t){266,419,321,467};
        icon=HOME;
    }
    if(animate && keep && from==LAUNCHER && !shortcut && launcher_icon(page,&source))icon=page;
    if(keep && (from==HOME || from==CARDS)){
        origin.child=PAGE_COUNT;
        if(animate && origin.launch){
            origin.parent=from;origin.child=icon=page;
            source=origin.return_to=origin.tap;
        }
    }else if(closing && origin.parent==page && origin.child==from){
        source=origin.return_to;icon=from;
        origin.child=PAGE_COUNT;
    }
    bool reverse=closing && reveal_page.page==root && reveal_page.icon==from;
    if(reverse){source=reveal_page.source;icon=from;}
    lv_obj_t *outgoing=NULL;
    push_same=pop_same=false;
    if(prepared && from==HOME){
        parked.valid=true;
        parked.interests=interests;parked.changed=0;
        parked.options=system_options();parked.preferences=watch_preferences();
        parked.arrival=notice_arrival();parked.unread=system_unread();
        shell_park_home();
    }
    shell_leave(page);
    unmount();
    if(keep){
        if(applying)clear_under();
        if(ancestor && ancestor_page==HOME)forget_parked();
        if(ancestor)lv_obj_delete(ancestor);
        ancestor=under;ancestor_page=under_page;
        if(ancestor)lv_obj_add_flag(ancestor,LV_OBJ_FLAG_HIDDEN);
        if(from!=HOME || !parked.valid)freeze_tree(root);
        under=root;under_page=from;
        lv_obj_add_flag(under,LV_OBJ_FLAG_CLICKABLE);
        if(!animate || shortcut)lv_obj_add_flag(under,LV_OBJ_FLAG_HIDDEN);
        if(applying){
            reveal_page.backdrop=under;
            under=NULL;
        }
        if(shortcut){
            reveal_page.backdrop=ancestor;ancestor=NULL;
            lv_obj_remove_flag(reveal_page.backdrop,LV_OBJ_FLAG_HIDDEN);
        }
        if(prepared)root=prepared;
        else{
            // Build offscreen. The first dirty area belongs to the
            // aperture, not to an empty full-size page.
            lv_display_t *display=lv_obj_get_display(root);
            if(animate)lv_display_enable_invalidation(display,false);
            root=new_page();
            if(animate){
                lv_obj_add_flag(root,LV_OBJ_FLAG_HIDDEN);
                lv_display_enable_invalidation(display,true);
            }
        }
    }else if(closing){
        // Rebuild the destination in its existing slot below the retiring
        // page. No third copy, and the new app owns all service callbacks.
        outgoing=root;freeze_tree(outgoing);
        root=under;under=ancestor;under_page=ancestor_page;ancestor=NULL;
        lv_obj_clean(root);
        lv_obj_add_flag(root,LV_OBJ_FLAG_CLICKABLE);
        if(page==HOME)clear_under();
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
    if(!prepared)active->create();
    deliver(ALL);
    shell_intro(from,page);
    if(page!=HOME){
        // Keep native lists and buttons out of the home gesture strip.
        lv_obj_t *strip=lv_obj_create(root);
        lv_obj_remove_style_all(strip);
        lv_obj_set_size(strip,W,HOME_EDGE);lv_obj_set_pos(strip,0,H-HOME_EDGE);
        lv_obj_remove_flag(strip,LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_flag(strip,UI_HIT_ONLY|LV_OBJ_FLAG_CLICKABLE|LV_OBJ_FLAG_PRESS_LOCK|LV_OBJ_FLAG_EVENT_BUBBLE);
    }
    // Resolve the bar and gesture strip while a new page is still hidden.
    // Otherwise their first layout transfers two full-width bands behind
    // the small opening symbol, even though neither band is visible.
    lv_obj_update_layout(root);
    alert_mount();
    if(outgoing){
        // On a fast reversal the uncovered part of the parent may have
        // changed since the press. Redraw it before shrinking the window.
        if(start==1000)page_hidden(root,false);
        else lv_obj_remove_flag(root,LV_OBJ_FLAG_HIDDEN);
        if(!reverse && page==LAUNCHER && launcher_icon(from,&source))icon=from;
        page_begin(outgoing,source,icon,true,start,shared_bar);
    }else if(animate && keep){
        page_hidden(root,false);
        page_begin(root,source,icon,false,start,shared_bar);
    }
    returning=false;
    schedule();
}
void watch_show(watch_page page){mount_page(page,NULL,false);}
void apply_face(void){mount_page(HOME,NULL,true);}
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
    else if(slide.shield && current==HOME){drag.speed=0;slide_settle(false);}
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
    // Keep the expanded notification visible during launch. The grid is
    // mounted only as a back destination, never as a visible intermediate.
    if(asleep || alert_active())return;
    returning=true;
    push_detail(LAUNCHER);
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
    else if(action<PAGE_COUNT){
        origin.launch=origin.queued;
        watch_show((watch_page)action);
        origin.launch=false;
    }
    else if(action==TOGGLE||action==RESET)timer_action(action);
    else if(action==BACK)watch_back();
    else face_action(action);
}
void request_from(lv_obj_t *o,int action){
    request(action);
    if(!queued || pending!=action || (current!=HOME && current!=CARDS) ||
       (unsigned)action>=PAGE_COUNT || action==CONTROL || action==INBOX ||
       action==LAUNCHER || action==PICKER || action==CARDS ||
       (!registry[action].listed && action!=ENERGY))return;
    lv_area_t a;
    lv_obj_get_coords(o,&a);
    if(current==CARDS && lv_obj_get_child_count(o)){
        // The row's glyph is the shared element, even when the text or the
        // trailing value was tapped. Avoid crossfading a 370 px wide slab.
        lv_area_t mark;lv_obj_get_coords(lv_obj_get_child(o,0),&mark);
        int x=(mark.x1+mark.x2)/2,y=(mark.y1+mark.y2)/2;
        if(y>=30 && y<H-30)a=(lv_area_t){x-29,y-29,x+29,y+29};
    }
    origin.tap=(lv_area_t){LV_MAX(0,a.x1),LV_MAX(0,a.y1),LV_MIN(W-1,a.x2),LV_MIN(H-1,a.y2)};
    origin.queued=lv_area_get_width(&origin.tap)>=42 && lv_area_get_height(&origin.tap)>=42 &&
                  lv_area_get_height(&origin.tap)<H/2;
}
void request(int action){
    if(asleep || (alert_active() && action!=ALERT_OK && action!=ALERT_END))return;
    if(action==INBOX && queued && pending>=ROW_FIRST)return;
    pending=action;origin.queued=false;
    if(!queued)queued=lv_async_call(dispatch,NULL)==LV_RESULT_OK;
}
#ifdef WATCH206_WIRELESS
void wireless_refresh_page(void){
    // A driver update must not overwrite a pending touch or navigation.
    if(!queued)request(current);
}
#endif
static void finish_back(lv_anim_t *a){
    (void)a;
    if(returning && !asleep && !alert_active())request(drag.home?HOME:BACK);
}
static void complete_edge(void){
    returning=true;
    int target=drag.edge?W:drag.home*(drag.horizontal?W:H);
    glide(root,offset_page,drag.offset,target,drag.speed,finish_back);
}
#include "launcher_slide.inc"
static void gestures(lv_event_t *e){
    lv_event_code_t code=lv_event_get_code(e);
    if(code==LV_EVENT_INDEV_RESET || code==LV_EVENT_PRESS_LOST){
        if(!drag.tracking)return;
        if(slide.shield)slide_lost();
        else{
            if(current==PICKER)picker_cancel();
            if(current==LAUNCHER || current==CARDS)launcher_cancel();
            drag.tracking=false;drag.cancelled=true;
            drag.speed=0;settle();
        }
        return;
    }
    lv_indev_t *in=lv_indev_active();
    if(asleep || !in || alert_active())return;
    lv_point_t pt;
    lv_indev_get_point(in,&pt);
    if(code==LV_EVENT_PRESSED){
        system_input();
        if(slide.shield){
            slide_take_over(pt);
            return;
        }
        // The draw clip does not change LVGL's hit test. A second tap on
        // the old picture must not operate a still-hidden button underneath.
        if(reveal_page.page && reveal_page.icon!=PAGE_COUNT && pt.x>=HOME_EDGE){
            lv_area_t v=reveal_page.visible;
            bool inside=pt.x>=v.x1 && pt.x<=v.x2 && pt.y>=v.y1 && pt.y<=v.y2;
            if(inside==reveal_page.closing || (!reveal_page.closing && reveal_page.progress<BODY_IN)){
                drag.tracking=false;drag.cancelled=true;
                lv_indev_wait_release(in);
                return;
            }
        }
        if(drag.offset && (drag.edge || drag.home) && lv_anim_delete(root,offset_page)){
            returning=drag.blocked=drag.scrolling=false;
            drag.tracking=drag.cancelled=true;
            drag.anchor=pt;
            if(drag.horizontal)drag.anchor.x-=drag.offset;
            else drag.anchor.y-=drag.offset;
            sample_start(pt);
            return;
        }
        returning=false;stop_motion();
        drag.blocked=drag.edge=false;drag.home=0;
        drag.anchor=pt;
        sample_start(pt);
        if(current==LAUNCHER || current==CARDS)drag.grid_top=launcher_begin();
        drag.tracking=true;
        drag.cancelled=drag.scrolling=false;
        return;
    }
    if(!drag.tracking || drag.blocked){
        if(code==LV_EVENT_RELEASED)drag.tracking=false;
        return;
    }
    int dx=pt.x-drag.anchor.x,dy=pt.y-drag.anchor.y;
    if(!drag.cancelled && !dx && !dy)sample_start(pt);
    if(!drag.cancelled && LV_MAX(LV_ABS(dx),LV_ABS(dy))>=12){
        drag.cancelled=true;
        release_surface(lv_event_get_target_obj(e));
        drag.horizontal=LV_ABS(dx)>LV_ABS(dy);
        drag.edge=current!=HOME && drag.anchor.x<20 && drag.horizontal && dx>0;
        if(current==PICKER && (!drag.horizontal || drag.edge))picker_cancel();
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
        if(drag.home && ancestor && ancestor_page==HOME){
            prepare_home();page_hidden(ancestor,false);
        }
        if(drag.home && under && under_page==HOME &&
           current!=LAUNCHER && current!=CONTROL && current!=CARDS && current!=INBOX)
            page_hidden(under,false);
        if(drag.edge && under && (under_page==parent_page[current] || under_page==current || (current==EDITOR && under_page==PICKER))){
            if(under_page==HOME)prepare_home();
            page_hidden(under,false);
        }
    }
    if(lv_indev_get_scroll_obj(in))drag.scrolling=true;
    int travel=drag.horizontal?dx:dy;
    int cross=drag.horizontal?dy:dx;
    bool released=code==LV_EVENT_RELEASED;
    if(drag.cancelled)sample_speed(pt);
    if(!slide.shield && drag.cancelled && !drag.scrolling && !drag.edge &&
       LV_ABS(travel)>LV_ABS(cross)){
        if(current==HOME){
            watch_page page=drag.horizontal?(dx<0?CARDS:INBOX):(dy<0?LAUNCHER:CONTROL);
            slide_begin(page,travel<0?-1:1);
        }else if(drag.home && under && under_page==HOME &&
                 (current==LAUNCHER || current==CONTROL || current==CARDS || current==INBOX)){
            slide_begin(current,-drag.home);
        }
    }
    if(slide.shield){
        slide_drag(travel,released);
        return;
    }
    if(released)drag.tracking=false;
    if(!drag.cancelled)return;
    if((current==CARDS
#ifdef WATCH206_MUSIC
        || current==LAUNCHER
#endif
       ) && !drag.horizontal && !drag.home){
        launcher_scroll(dy,released,drag.speed);
        return;
    }
    if(drag.home){
        int distance=LV_CLAMP(0,drag.home*travel,drag.horizontal?W:H);
        offset_page(root,distance*drag.home);
        if(released){
            if(distance>=HOME_TRAVEL && distance>LV_ABS(cross) && !drag.scrolling)complete_edge();
            else settle();
        }
        return;
    }
    if(drag.edge){
        offset_page(root,LV_CLAMP(0,dx,W));
        if(released){
            if(dx>=137 || (dx>=62 && drag.speed>=700))complete_edge();
            else settle();
        }
        return;
    }
    if(current==PICKER && drag.horizontal && !drag.scrolling)
        picker_drag(dx,drag.speed,released);
}
static lv_obj_t *new_page(void){
    lv_obj_t *page=lv_obj_create(lv_screen_active());
    lv_obj_remove_style_all(page);
    lv_obj_set_pos(page,0,0);
    lv_obj_set_size(page,W,H);
    lv_obj_remove_flag(page,LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(page,C(0x000000),0);
    lv_obj_set_style_bg_opa(page,LV_OPA_COVER,0);
#ifdef SLIDE_CACHE
    lv_obj_add_event_cb(page,raster_draw,LV_EVENT_DRAW_MAIN|LV_EVENT_PREPROCESS,NULL);
#endif
    lv_obj_add_event_cb(page,edge_light,LV_EVENT_DRAW_POST,NULL);
    lv_obj_add_event_cb(page,gestures,LV_EVENT_PRESSED,NULL);
    lv_obj_add_event_cb(page,gestures,LV_EVENT_PRESSING,NULL);
    lv_obj_add_event_cb(page,gestures,LV_EVENT_RELEASED,NULL);
    lv_obj_add_event_cb(page,gestures,LV_EVENT_PRESS_LOST,NULL);
    lv_obj_add_event_cb(page,gestures,LV_EVENT_INDEV_RESET,NULL);
    return page;
}
#include "alerts.inc"
void watch_init(const watch_data *d){
    data=*d;data.done=false;data.quota=-1;
    lv_obj_set_style_bg_color(lv_screen_active(),C(0),0);
    lv_obj_remove_flag(lv_screen_active(),LV_OBJ_FLAG_SCROLLABLE);
    root=new_page();
    raster_init();
    alarm=lv_timer_create(deadline,1000,NULL);
    lv_indev_t *dev=lv_indev_get_next(NULL);if(dev)lv_indev_set_long_press_time(dev,500);
    shell_init();
    chrono_init();
    alarms_init();
    focus_init();
    watch_show(HOME);
}
