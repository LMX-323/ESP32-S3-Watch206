static struct {
    bool alarm,timer,full,sleeping,exiting,right,restarting,timer_full;
    lv_obj_t *overlay,*panel,*thumb,*prompt,*digits,*badge,*title,*caption;
    lv_obj_t *actions[2];
    int progress,top,bottom,home_y,sheet_y,shade_y,exit_from;
    int start,thumb_x;
    bool dragging;
} reminder;
bool alert_exiting(void){return reminder.exiting;}
bool alert_active(void){return reminder.alarm || reminder.timer || reminder.exiting;}

static void thumb_trail(lv_event_t *e){
    if(!reminder.thumb_x)return;
    lv_area_t a;lv_obj_get_coords(lv_event_get_target_obj(e),&a);
    a.x2=a.x1+reminder.thumb_x+59;
    lv_draw_rect_dsc_t d;lv_draw_rect_dsc_init(&d);
    d.bg_color=C(0x53446c);d.radius=30;
    lv_draw_rect(lv_event_get_layer(e),&d,&a);
}
static void slide_thumb(void *o,int32_t x){
    int old=reminder.thumb_x;
    if(old==x)return;
    reminder.thumb_x=x;
    // A moving knob invalidates both end positions. Fill a gap between
    // them only when a fast swipe skips more than one knob diameter.
    if(LV_ABS(x-old)>60){
        lv_obj_t *rail=lv_obj_get_parent(o);
        lv_area_t a;lv_obj_get_coords(rail,&a);
        a.x2=a.x1+LV_MAX(x,old)-1;
        a.x1+=LV_MIN(x,old)+60;
        lv_obj_invalidate_area(rail,&a);
    }
    lv_obj_set_x(o,x);
    perf_num(reminder.prompt,LV_STYLE_TEXT_OPA,LV_CLAMP(0,255-4*(x-60),255));
}
static void slide_end(lv_event_t *e){
    lv_event_code_t code=lv_event_get_code(e);
    if(reminder.exiting)return;
    if(code==LV_EVENT_INDEV_RESET || code==LV_EVENT_PRESS_LOST){
        if(reminder.dragging){
            reminder.dragging=false;
            animate_ui(reminder.thumb,slide_thumb,reminder.thumb_x,0,190);
        }
        return;
    }
    if(!lv_indev_active())return;
    lv_point_t p;lv_indev_get_point(lv_indev_active(),&p);
    if(code==LV_EVENT_PRESSED){
        // A second contact catches the knob at its actual position.
        lv_area_t a;lv_obj_get_coords(reminder.thumb,&a);
        reminder.dragging=p.x>=a.x1-3 && p.x<=a.x2+4;
        if(reminder.dragging){
            lv_anim_delete(reminder.thumb,slide_thumb);
            reminder.start=p.x-reminder.thumb_x;
        }
        return;
    }
    if(!reminder.dragging)return;
    int dx=LV_CLAMP(0,p.x-reminder.start,270);
    slide_thumb(reminder.thumb,dx);
    if(code==LV_EVENT_RELEASED){
        reminder.dragging=false;
        if(dx==270)request(ALERT_END);
        else animate_ui(reminder.thumb,slide_thumb,dx,0,150+dx/4);
    }
}

// Feather just the advancing edges instead of blending the whole face.
enum { ALERT_EDGE=32, SHEET_RADIUS=28 };
// A soft leading edge dims each row once as the sheet rises. The mask is
// stationary behind the sheet at rest. Only the swept band changes on exit.
static void sheet_shade(lv_event_t *e){
    lv_layer_t *layer=lv_event_get_layer(e);
    int y=reminder.shade_y;
    if(y>layer->_clip_area.y2)return;
    lv_draw_rect_dsc_t d;lv_draw_rect_dsc_init(&d);
    d.bg_color=C(0);d.bg_opa=142;
    lv_area_t a={0,y+ALERT_EDGE,W-1,H-1};
    if(a.y1<=layer->_clip_area.y2)lv_draw_rect(layer,&d,&a);
    if(y+ALERT_EDGE>layer->_clip_area.y1){
        d.bg_grad.dir=LV_GRAD_DIR_VER;
        d.bg_grad.stops[0].color=d.bg_grad.stops[1].color=C(0);
        d.bg_grad.stops[1].opa=LV_OPA_COVER;
        a.y1=y;a.y2=y+ALERT_EDGE-1;
        lv_draw_rect(layer,&d,&a);
    }
}
static void shade_to(int p){
    int y=H-(H+ALERT_EDGE)*p/1000;
    int old=reminder.shade_y;
    if(old==y)return;
    reminder.shade_y=y;
    lv_area_t band={0,LV_MIN(y,old),W-1,LV_MAX(y,old)+ALERT_EDGE-1};
    lv_obj_invalidate_area(reminder.overlay,&band);
}
static void alert_edge(lv_layer_t *layer,int y,bool top){
    lv_area_t a={0,y,W-1,y+ALERT_EDGE-1};
    if(a.y2<layer->_clip_area.y1 || a.y1>layer->_clip_area.y2)return;
    lv_draw_rect_dsc_t d;lv_draw_rect_dsc_init(&d);
    d.bg_grad.dir=LV_GRAD_DIR_VER;
    d.bg_grad.stops[0].color=d.bg_grad.stops[1].color=C(0);
    d.bg_grad.stops[top?1:0].opa=LV_OPA_COVER;
    lv_draw_rect(layer,&d,&a);
}
// The opaque full alert opens out from the clock. LVGL restores the layer's
// clip after drawing the panel and its children. No scaled page or alpha layer.
static void alert_clip(lv_event_t *e){
    if(lv_event_get_code(e)==LV_EVENT_COVER_CHECK){
        const lv_area_t *a=lv_event_get_cover_area(e);
        if(a->y1<reminder.top || a->y2>reminder.bottom)
            lv_event_set_cover_res(e,LV_COVER_RES_MASKED);
        return;
    }
    lv_layer_t *layer=lv_event_get_layer(e);
    if(!reminder.sleeping || reminder.exiting){
        alert_edge(layer,reminder.top-ALERT_EDGE,true);
        alert_edge(layer,reminder.bottom+1,false);
    }
    layer->_clip_area.y1=LV_MAX(layer->_clip_area.y1,reminder.top);
    layer->_clip_area.y2=LV_MIN(layer->_clip_area.y2,reminder.bottom);
}
static void alert_band(int y1,int y2){
    if(y1>y2)return;
    lv_area_t band={0,y1,W-1,y2};
    lv_obj_invalidate_area(reminder.panel,&band);
}
static void alert_badge(lv_event_t *e){
    lv_area_t a;lv_obj_get_coords(lv_event_get_target_obj(e),&a);
    lv_draw_arc_dsc_t d;lv_draw_arc_dsc_init(&d);
    d.center.x=a.x1+26;d.center.y=a.y1+26;d.radius=26;
    d.start_angle=270;d.end_angle=270+LV_CLAMP(0,reminder.progress-640,360);
    d.color=C(reminder.alarm?0xc395ff:0xff994e);
    d.width=2;d.rounded=true;
    if(d.end_angle>d.start_angle)lv_draw_arc(lv_event_get_layer(e),&d);
}
static void alert_full(int p,int previous){
    int height=lv_obj_get_style_text_font(reminder.digits,0)->line_height;
    int resting=204-height/2;
    int origin=reminder.restarting?UI_TIMER_CENTER_Y-height/2:reminder.home_y;
    int t=1000-p;
    // A sleeping display is already black. No curtain is needed behind
    // the entering text, or when a snoozed alarm returns to sleep.
    bool black=reminder.sleeping && (!reminder.exiting || (reminder.alarm && !reminder.right));
    int edge=black?0:LV_MAX(0,1000-3*p/2);
    int top=origin*edge/1000,bottom=H-1-(H-origin-height)*edge/1000;
    if(top!=reminder.top)
        alert_band(LV_MIN(top,reminder.top)-ALERT_EDGE,LV_MAX(top,reminder.top)-1);
    if(bottom!=reminder.bottom)
        alert_band(LV_MIN(bottom,reminder.bottom)+1,LV_MAX(bottom,reminder.bottom)+ALERT_EDGE);
    reminder.top=top;reminder.bottom=bottom;
    lv_obj_set_y(reminder.digits,resting+(origin-resting)*t*t/1000000);
    if(!reminder.restarting && (!reminder.alarm || watch_face()!=4))
        perf_num(reminder.digits,LV_STYLE_TEXT_OPA,LV_CLAMP(0,p*255/420,255));
    // A high or low Mono clock must clear the captions before they brighten.
    int fade=LV_CLAMP(0,(p-580)*255/310,255);
    perf_num(reminder.title,LV_STYLE_TEXT_OPA,fade);
    perf_num(reminder.caption,LV_STYLE_TEXT_OPA,fade);
    perf_num(reminder.badge,LV_STYLE_OPA,LV_CLAMP(0,(p-490)*255/190,255));
    if(p>=640 || previous>=640)lv_obj_invalidate(reminder.badge);
    // Wait for the aperture to clear each button. The two actions settle in
    // sequence and only their visible area is interactive.
    for(int i=0;i<2;i++){
        int delay=reminder.alarm?(i?640:480):(i?610:560);
        int opacity=LV_CLAMP(0,(p-delay)*255/310,255);
        int y=reminder.alarm?(i?409:332):396;
        lv_obj_t *action=reminder.actions[i];
        lv_obj_set_y(action,y+14*(255-opacity)/255);
        perf_num(action,LV_STYLE_OPA,opacity);
        lv_obj_set_flag(action,LV_OBJ_FLAG_CLICKABLE,!reminder.exiting && opacity>=200);
    }
}
// Keep the opaque centre separate from the two rounded ends. LVGL can
// start these DMA strips at the sheet, skipping the dial and scrim below.
static void slide_sheet(int y){
    lv_obj_t *panel=reminder.panel;
    int old=lv_obj_get_y(panel);
    if(old==y)return;
    int x=lv_obj_get_x(panel),right=x+lv_obj_get_width(panel)-1,h=lv_obj_get_height(panel);
    lv_display_t *display=lv_obj_get_display(panel);
    lv_display_enable_invalidation(display,false);
    lv_obj_set_y(panel,y);
    lv_obj_move_to(panel,x,y);
    lv_display_enable_invalidation(display,true);
    int first=(y+SHEET_RADIUS+1)&~1,last=(y+h-SHEET_RADIUS)&~1;
    dirty_strip(x,LV_MIN(y,old),right,first-1);
    dirty_strip(x,first,right,last-1);
    dirty_strip(x,last,right,LV_MAX(y,old)+h-1);
}
static void reveal(void *o,int32_t p){
    (void)o;
    int previous=reminder.progress;
    reminder.progress=p;
    if(reminder.full){alert_full(p,previous);return;}
    shade_to(p);
    if(reminder.exiting){
        int rest=p*1000/reminder.exit_from;
        if(reminder.right)lv_obj_set_x(reminder.panel,10+(W-10)*(1000-rest)/1000);
        else slide_sheet(H-(H-reminder.sheet_y)*rest/1000);
        return;
    }
    // Short tactile overshoot. Both sides of the crest have zero velocity.
    int t=LV_MAX(0,750-p),u=LV_MAX(0,p-750);
    int lift=(187*t*t+281250)/562500;
    int settle=(11*u*u*(750-2*u)+7812500)/15625000;
    slide_sheet(315+lift+settle);
}
static lv_obj_t *option(int x,int y,int w,unsigned color,const char *name,int action){
    lv_obj_t *o=ui_surface(reminder.panel,x,y,w,59,29,color,action,true);
    label(o,0,16,w,UI_BODY,color==UI_TRACK?WHITE:DARK,name);
    return o;
}
void alert_mount(void){
    if(!alert_active())return;
    bool full=reminder.full,ringing=reminder.alarm;
    reminder.dragging=false;
    reminder.shade_y=H;
    lv_display_t *display=lv_obj_get_display(root);
    if(!full)lv_display_enable_invalidation(display,false);
    lv_obj_t *o=reminder.overlay=box(root,0,0,W,H,0,0);
    if(!full){
        lv_obj_add_flag(o,LV_OBJ_FLAG_HIDDEN);
        lv_display_enable_invalidation(display,true);
        lv_obj_add_event_cb(o,sheet_shade,LV_EVENT_DRAW_MAIN,NULL);
    }
    lv_obj_add_flag(o,LV_OBJ_FLAG_CLICKABLE);
    // A waking alert starts on black, so private data underneath cannot
    // flash while its aperture opens.
    lv_obj_set_style_bg_opa(o,full && reminder.sleeping?LV_OPA_COVER:LV_OPA_TRANSP,0);
    lv_obj_t *p=reminder.panel=box(o,full?0:10,full?0:H,full?W:390,full?H:176,full?0:SHEET_RADIUS,full?0:PANEL);
    unsigned color=ringing?0xc395ff:0xff994e;
    char text[32];const char *rule="";
    if(ringing)alarm_summary(text,&rule);
    else snprintf(text,sizeof text,"%02u:%02u:%02u",duration/3600,duration/60%60,duration%60);
    if(full){
        reminder.top=0;reminder.bottom=H-1;
        lv_obj_add_event_cb(p,alert_clip,LV_EVENT_DRAW_MAIN_BEGIN,NULL);
        lv_obj_add_event_cb(p,alert_clip,LV_EVENT_COVER_CHECK,NULL);
        lv_obj_t *badge=reminder.badge=box(p,W/2-26,62,52,52,26,ringing?0x261c35:0x331b0a);
        lv_obj_add_event_cb(badge,alert_badge,LV_EVENT_DRAW_MAIN,NULL);
        glyph(badge,9,9,ringing?ALARMS:TIMER,color);
        reminder.title=label(p,20,121,370,UI_BODY,color,ringing?"闹钟响了":"倒计时结束");
        bool mono=ringing && watch_face()==4;
        const lv_font_t *font=mono?&dial_126:!ringing && duration>=3600?&watch_82:&dial_102;
        reminder.home_y=mono?mono_clock_y():204-font->line_height/2;
        reminder.digits=label(p,0,reminder.home_y,W,font,WHITE,ringing?text:"00:00");
        reminder.caption=label(p,20,274,370,UI_BODY,GRAY,ringing?rule:text);
    }else{
        glyph(p,22,30,ringing?ALARMS:TIMER,color);
        left(p,68,30,156,UI_BODY,WHITE,ringing?text:"倒计时结束");
        if(!ringing)label(p,224,30,144,UI_BODY,color,text);
    }
    if(ringing){
        reminder.actions[0]=option(full?40:181,full?332:16,full?330:191,color,"5 分钟后提醒",ALERT_OK);
        lv_obj_t *rail=reminder.actions[1]=box(p,full?40:30,full?409:94,330,60,30,UI_TRACK);
        reminder.thumb_x=0;
        lv_obj_add_event_cb(rail,thumb_trail,LV_EVENT_DRAW_MAIN,NULL);
        reminder.prompt=label(rail,100,16,130,UI_BODY,WHITE,"滑动结束");
        reminder.thumb=box(rail,0,0,60,60,30,color);
        label(reminder.thumb,0,16,60,UI_BODY,DARK,">");
        lv_obj_add_flag(rail,LV_OBJ_FLAG_CLICKABLE|LV_OBJ_FLAG_PRESS_LOCK);
        lv_obj_add_event_cb(rail,slide_end,LV_EVENT_PRESSED,NULL);
        lv_obj_add_event_cb(rail,slide_end,LV_EVENT_PRESSING,NULL);
        lv_obj_add_event_cb(rail,slide_end,LV_EVENT_RELEASED,NULL);
        lv_obj_add_event_cb(rail,slide_end,LV_EVENT_PRESS_LOST,NULL);
        lv_obj_add_event_cb(rail,slide_end,LV_EVENT_INDEV_RESET,NULL);
    }else{
        reminder.actions[0]=option(full?38:18,full?396:95,158,UI_TRACK,"关闭",ALERT_END);
        reminder.actions[1]=option(full?210:208,full?396:95,164,color,"再来一次",ALERT_OK);
    }
    if(full){status_front();status_clock(!ringing);}
    else{lv_obj_update_layout(o);page_hidden(o,false);}
    hide_banner();
    animate_from(o,reveal,0,1000,full?340:300,full?1420:750,NULL);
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
        if(current==PICKER)picker_cancel();
        if((current==CARDS || current==LAUNCHER) && !slide.shield)launcher_cancel();
        stop_motion();
        if(pending_alert)lv_obj_delete(reminder.overlay);
        alert_mount();
    }
}
static void finish_alert(lv_anim_t *a){
    (void)a;
    bool sleep=reminder.alarm && reminder.sleeping && !reminder.right;
    bool restart=reminder.restarting;reminder.restarting=false;
    if(reminder.alarm)reminder.alarm=false;else reminder.timer=false;
    reminder.exiting=false;reminder.right=false;
    if(asleep)return;
    if(!reminder.full && reminder.shade_y==H)page_hidden(reminder.overlay,true);
    lv_obj_delete(reminder.overlay);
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
    else if(current==CARDS)shell_update(ALL);
    else if(current==INBOX)watch_show(current);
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
    int start=1000;
    if(reminder.full){
        start=reminder.progress;
        if(!reminder.restarting){
            status_clock(false);
            if(reminder.alarm && watch_face()==4)reminder.home_y=mono_clock_y();
        }
        if(!reminder.alarm || !reminder.sleeping || reminder.right)
            lv_obj_set_style_bg_opa(reminder.overlay,LV_OPA_TRANSP,0);
    }else{
        reminder.sheet_y=lv_obj_get_y(reminder.panel);
        start=reminder.exit_from=LV_MAX(1,reminder.progress);
    }
    // Tied to actual completion, including power-saving timing and reversals.
    animate_from(reminder.overlay,reveal,start,0,reminder.full?310:195,-start,finish_alert);
}
