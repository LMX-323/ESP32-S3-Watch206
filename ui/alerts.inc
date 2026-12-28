static struct {
    bool alarm,timer,full,sleeping,exiting,right,restarting,timer_full;
    lv_obj_t *overlay,*panel,*thumb,*digits,*return_time;
    int home_y;
    lv_point_t clock_origin;
    int start;
    bool dragging;
} reminder;
bool alert_exiting(void){return reminder.exiting;}
bool alert_active(void){return reminder.alarm || reminder.timer || reminder.exiting;}
static void slide_thumb(void *o,int32_t x){lv_obj_set_x(o,x);}
static void slide_end(lv_event_t *e){
    lv_point_t p;lv_indev_get_point(lv_indev_active(),&p);
    lv_area_t a;lv_obj_get_coords(lv_event_get_current_target_obj(e),&a);
    if(lv_event_get_code(e)==LV_EVENT_PRESSED){
        reminder.dragging=p.x-a.x1<64;reminder.start=p.x;
        return;
    }
    if(!reminder.dragging)return;
    int dx=LV_CLAMP(0,p.x-reminder.start,270);
    lv_obj_set_x(reminder.thumb,dx);
    if(lv_event_get_code(e)==LV_EVENT_RELEASED){
        reminder.dragging=false;
        if(dx==270)request(ALERT_END);
        else animate_ui(reminder.thumb,slide_thumb,dx,0,180);
    }
}
static void reveal(void *o,int32_t p){
    if(reminder.full){
        bool move=reminder.alarm && (!reminder.sleeping || (reminder.exiting && reminder.right)) && watch_face()==4;
        int visible=move?p:LV_CLAMP(0,(p-150)*1000/850,1000);
        // Keep the two sets of controls from ever drawing on top of each other.
        int background=move || reminder.return_time?p:1000;
        if(reminder.restarting){
            visible=LV_CLAMP(0,(p-550)*1000/450,1000);
            background=LV_MIN(1000,p*1000/550);
        }
        lv_obj_set_style_bg_opa(o,background*255/1000,0);
        lv_obj_set_style_opa(reminder.panel,visible*255/1000,0);
        if(reminder.return_time){
            lv_obj_t *time=reminder.return_time;
            lv_obj_set_pos(time,reminder.clock_origin.x*p/1000,
                reminder.home_y+(reminder.clock_origin.y-reminder.home_y)*p/1000);
            lv_obj_set_style_transform_scale(time,256-220*p/1000,0);
        }
        lv_obj_t *digits=reminder.digits;
        if(move){
            lv_obj_set_y(digits,reminder.home_y+(156-reminder.home_y)*p/1000);
            lv_obj_set_style_transform_scale(digits,256-89*p/1000,0);
        }else{
            lv_obj_set_style_opa(digits,reminder.restarting?255:LV_MIN(255,p*255/550),0);
            if(reminder.restarting){
                lv_obj_set_y(digits,138+30*p/1000);
                lv_obj_set_style_transform_scale(digits,300-44*p/1000,0);
            }
        }
        return;
    }
    lv_obj_set_style_bg_opa(o,p*150/1000,0);
    int y;
    if(reminder.exiting)y=326+176*(1000-p)/1000;
    else if(p<750){
        int t=750-p;y=315+187*t*t/(750*750);
    }else{
        int t=p-750;y=315+11*t*t*(750-2*t)/15625000;
    }
    if(reminder.right)lv_obj_set_x(reminder.panel,W*(1000-p)/1000);
    else lv_obj_set_y(reminder.panel,y);
}
static void option(int x,int y,int w,unsigned color,const char *name,int action){
    lv_obj_t *o=ui_surface(reminder.panel,x,y,w,59,29,color,action,true);
    label(o,0,16,w,UI_BODY,color==UI_TRACK?WHITE:DARK,name);
}
void alert_mount(void){
    if(!alert_active())return;
    bool full=reminder.full,ringing=reminder.alarm;
    lv_obj_t *o=reminder.overlay=box(root,0,0,W,H,0,0);
    lv_obj_add_flag(o,LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *p=reminder.panel=box(o,full?20:10,full?46:326,full?370:390,full?456:176,full?0:24,full?0:PANEL);
    unsigned color=ringing?0xc395ff:0xff994e;
    char text[32];const char *rule="";
    if(ringing)alarm_summary(text,&rule);
    else snprintf(text,sizeof text,"%02u:%02u:%02u",duration/3600,duration/60%60,duration%60);
    glyph(p,full?167:22,full?27:30,ringing?ALARMS:TIMER,color);
    if(full){
        label(p,0,75,370,UI_BODY,color,ringing?"闹钟响了":"倒计时结束");
        bool mono=ringing && watch_face()==4;
        reminder.home_y=mono?mono_clock_y():186;
        reminder.digits=label(o,0,mono?156:168,W,mono?&dial_126:&watch_82,WHITE,ringing?text:"00:00");
        lv_obj_set_style_transform_pivot_x(reminder.digits,W/2,0);
        lv_obj_set_style_transform_pivot_y(reminder.digits,mono?46:30,0);
        if(mono){
            lv_obj_set_style_text_letter_space(reminder.digits,4,0);
            lv_obj_set_style_transform_scale(reminder.digits,167,0);
            mono_clock_hidden(true);
        }
        label(p,0,228,370,UI_BODY,GRAY,ringing?rule:text);
    }else{
        left(p,68,30,156,UI_BODY,WHITE,ringing?text:"倒计时结束");
        if(!ringing)label(p,224,30,144,UI_BODY,color,text);
    }
    if(ringing){
        option(full?20:181,full?286:16,full?330:191,color,"5 分钟后提醒",ALERT_OK);
        lv_obj_t *rail=box(p,full?20:30,full?363:94,330,60,30,UI_TRACK);
        label(rail,0,16,330,UI_BODY,WHITE,"滑动结束");
        reminder.thumb=box(rail,0,0,60,60,30,color);
        label(reminder.thumb,0,16,60,UI_BODY,DARK,">");
        lv_obj_add_flag(rail,LV_OBJ_FLAG_CLICKABLE|LV_OBJ_FLAG_PRESS_LOCK);
        lv_obj_add_event_cb(rail,slide_end,LV_EVENT_PRESSED,NULL);
        lv_obj_add_event_cb(rail,slide_end,LV_EVENT_PRESSING,NULL);
        lv_obj_add_event_cb(rail,slide_end,LV_EVENT_RELEASED,NULL);
    }else{
        option(18,full?350:95,158,UI_TRACK,"关闭",ALERT_END);
        option(full?190:208,full?350:95,164,color,"再来一次",ALERT_OK);
    }
    reminder.return_time=NULL;
    if(full){status_front();status_clock(!ringing);}
    hide_banner();
    if(full)animate_ui(o,reveal,0,1000,450);
    else{
        lv_anim_t a;lv_anim_init(&a);lv_anim_set_var(&a,o);
        lv_anim_set_exec_cb(&a,reveal);lv_anim_set_values(&a,0,1000);
        lv_anim_set_duration(&a,300);lv_anim_start(&a);
    }
}
void alert_show(bool ringing){
    if(!ringing && !asleep && current==TIMER && !reminder.alarm)return;
    if(!active && !asleep && !root)return;
#ifdef WATCH206_MUSIC
    music_send(MUSIC_INTERRUPT,0);
#endif
    bool pending_alert=alert_active();
    if(reminder.exiting && ringing)return;
    if(ringing)reminder.alarm=true;
    else {reminder.timer=true;reminder.timer_full=asleep;}
    if(pending_alert && !ringing)return;
    reminder.sleeping=asleep;
    reminder.full=asleep || (ringing && current==HOME);
    if(asleep){if(reminder.full)current=HOME;watch_sleep(false);}
    else if(active){
        drag.tracking=returning=false;
        drag.cancelled=true;
        stop_motion();
        if(pending_alert)lv_obj_delete(reminder.overlay);
        alert_mount();
    }
}
static void finish_alert(lv_timer_t *t){
    (void)t;
    bool sleep=reminder.alarm && reminder.sleeping && !reminder.right;
    bool restart=reminder.restarting;reminder.restarting=false;
    if(reminder.alarm)reminder.alarm=false;else reminder.timer=false;
    reminder.exiting=false;reminder.right=false;
    if(asleep)return;
    lv_obj_delete(reminder.overlay);mono_clock_hidden(false);
    char time[16];const char *rule;
    if(alarm_summary(time,&rule)){reminder.alarm=true;alert_mount();return;}
    if(reminder.timer){
        reminder.full=reminder.timer_full;
        reminder.sleeping=reminder.timer_full;
        status_clock(current!=HOME || reminder.full);
        alert_mount();return;
    }
    if(sleep)watch_sleep(true);
    else if(restart && current==TIMER)timer_digits_visible(true);
    else if(reminder.full && current==HOME && !restart){status_clock(false);shell_notices_changed(false);}
    else if(reminder.full)watch_show(restart?TIMER:HOME);
    else if(current==HOME)shell_notices_changed(false);
    else if(current==ALARMS){alarms_bookmark();watch_show(current);}
    else if(current==CARDS || current==INBOX)watch_show(current);
}
void alert_action(int action){
    if(!alert_active() || reminder.exiting)return;
    bool ok=action==ALERT_OK;
    reminder.exiting=true;reminder.right=reminder.alarm && !ok;
    if(reminder.alarm)alarm_answer(ok);
    else if(ok){
        timer_action(TOGGLE);
        if(reminder.full){
            // Mount the running timer beneath the very same digits that enter it.
            lv_obj_set_parent(reminder.overlay,lv_screen_active());
            reminder.exiting=reminder.timer=false;
            returning=true;
            watch_show(TIMER);
            timer_digits_visible(false);
            reminder.restarting=reminder.exiting=reminder.timer=true;
            lv_obj_set_parent(reminder.overlay,root);
            status_front();timer_digits(reminder.digits,watch_seconds());
        }
    }
    if(reminder.full && !ok && !reminder.alarm){
        reminder.clock_origin=status_clock_origin();
        status_clock(false);mono_clock_hidden(true);
        reminder.home_y=mono_clock_y();
        lv_obj_t *time=reminder.return_time=label(reminder.overlay,reminder.clock_origin.x,reminder.clock_origin.y,W,&dial_126,WHITE,"");
        lv_label_set_text_fmt(time,"%02d:%02d",data.hour,data.minute);
        lv_obj_set_style_text_letter_space(time,4,0);
        lv_obj_set_style_transform_pivot_x(time,205,0);
        lv_obj_set_style_transform_pivot_y(time,46,0);
    }
    int ms=reminder.full?450:200;
    animate_ui(reminder.overlay,reveal,1000,0,ms);
    lv_timer_t *t=lv_timer_create(finish_alert,ms,NULL);lv_timer_set_repeat_count(t,1);
}
