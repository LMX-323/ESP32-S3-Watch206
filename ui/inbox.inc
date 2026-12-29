static void user_delete(unsigned id){
#ifdef WATCH206_IOS
    extern void ios_dismiss(uint32_t token);
    const notice *n=notices_find(id);
    if(n && n->kind==NOTICE_PHONE && n->dismiss_token && opt.bt && !notice_locked())
        ios_dismiss(n->dismiss_token);
#endif
    notices_delete(id);
}
enum { ROW_HEIGHT=108, ROW_GAP=12, ROW_PITCH=ROW_HEIGHT+ROW_GAP, INBOX_HEIGHT=366 };
typedef struct {
    lv_obj_t *card;
    unsigned id;
    int x,y,h,target;
    bool detailed;
} inbox_row;
static inbox_row rows[NOTICE_LIMIT];
static unsigned expanded,clear_ids[NOTICE_LIMIT],clear_count,new_count,seen;
static int inbox_y,swipe_start,swipe_y,insert_offset;
static lv_obj_t *list,*banner,*new_hint,*preview_list,*clear_button;
static lv_timer_t *confirm_timer,*banner_timer;
static unsigned banner_id,waiting_id,pressed_banner;
static bool low,appearing;
static void animate_y(void *o,int32_t y){lv_obj_set_y(o,y);}
static void row_drag(lv_event_t *e);
static int fill_notice(lv_obj_t *p,const notice *n,bool expand){
    unsigned k=n->scheduled?NOTICE_CALENDAR:n->kind,col=colors[k];
    const lv_font_t *text_font=UI_BODY,*source_font=UI_META;
#ifdef WATCH206_IOS
    if(n->kind==NOTICE_PHONE)text_font=source_font=&wrist_21;
#endif
    glyph(p,14,11,targets[k]<0?100+(int)k:targets[k],col);
    ui_line(p,58,18,190,source_font,col,notice_source(n),LV_TEXT_ALIGN_LEFT);
    char stamp[16];snprintf(stamp,sizeof stamp,"%02u:%02u",n->h,n->m);
    label(p,274,18,82,UI_META,GRAY,stamp);
    if(!n->read)box(p,258,24,10,10,5,col);
    if(!expand){
        ui_line(p,20,59,330,text_font,WHITE,headline(n),LV_TEXT_ALIGN_LEFT);
        return ROW_HEIGHT;
    }
    lv_obj_t *title=left(p,20,59,330,text_font,WHITE,headline(n));
    lv_label_set_long_mode(title,LV_LABEL_LONG_MODE_WRAP);
    lv_obj_update_layout(title);
    int top=73+lv_obj_get_height(title);
    if(*n->sender && !n->scheduled && *n->title && strcmp(n->sender,n->title)){
        lv_obj_t *subject=left(p,20,top,330,text_font,WHITE,n->title);
        lv_label_set_long_mode(subject,LV_LABEL_LONG_MODE_WRAP);
        lv_obj_update_layout(subject);top+=lv_obj_get_height(subject)+8;
    }
    lv_obj_t *text=left(p,20,top,330,text_font,GRAY,n->kind==NOTICE_PHONE?n->body:body[k]);
    lv_label_set_long_mode(text,LV_LABEL_LONG_MODE_WRAP);
    lv_obj_update_layout(text);
    return top+lv_obj_get_height(text)+20;
}
lv_obj_t *notice_card(lv_obj_t *parent,const notice *n,int y,int action,bool expand){
    lv_obj_t *p=ui_surface(parent,0,y,370,ROW_HEIGHT,20,PANEL,action,false);
    int height=fill_notice(p,n,expand);
    if(expand)lv_obj_set_height(p,height);
    if(action>=ROW_FIRST && action<ROW_FIRST+NOTICE_LIMIT){
        inbox_row *r=&rows[action-ROW_FIRST];
        *r=(inbox_row){.card=p,.id=n->id,.y=y,.h=height,.target=height,.detailed=expand};
        lv_obj_set_user_data(p,r);
        lv_obj_add_event_cb(p,row_drag,LV_EVENT_PRESSED,NULL);
        lv_obj_add_event_cb(p,row_drag,LV_EVENT_PRESSING,NULL);
        lv_obj_add_event_cb(p,row_drag,LV_EVENT_RELEASED,NULL);
        lv_obj_add_event_cb(p,row_drag,LV_EVENT_PRESS_LOST,NULL);
        lv_obj_add_event_cb(p,row_drag,LV_EVENT_INDEV_RESET,NULL);
    }
    return p;
}

// A single animation moves every neighbour from the geometry visible at the
// last tap. Slots keep their original click IDs while other rows slide away.
static struct { int from,to; bool follow; } scroll_plan;
static void manual_scroll(lv_event_t *e){(void)e;scroll_plan.follow=false;}
static void layout_rows(void *obj,int32_t p){
    if(obj!=list)return;
    int y=0;
    for(unsigned i=0;i<NOTICE_LIMIT;i++){
        inbox_row *r=&rows[i];
        if(!r->card)continue;
        lv_obj_set_y(r->card,r->y+(y-r->y)*p/1000);
        if(r->target!=r->h)lv_obj_set_height(r->card,r->h+(r->target-r->h)*p/1000);
        y+=r->target+ROW_GAP;
        if(p==1000 && r->detailed && r->id!=expanded){
            const notice *n=notices_find(r->id);
            if(!n)continue;
            r->detailed=false;lv_obj_clean(r->card);
            fill_notice(r->card,n,false);
        }
    }
    if(scroll_plan.follow && scroll_plan.from!=scroll_plan.to)
        lv_obj_scroll_to_y(list,scroll_plan.from+(scroll_plan.to-scroll_plan.from)*p/1000,LV_ANIM_OFF);
}
static void reflow(inbox_row *opening){
    lv_obj_stop_scroll_anim(list);
    lv_obj_update_layout(list);
    int y=0,scroll=lv_obj_get_scroll_y(list);
    scroll_plan.from=scroll;
    scroll_plan.follow=true;
    for(unsigned i=0;i<NOTICE_LIMIT;i++){
        inbox_row *r=&rows[i];
        if(!r->card)continue;
        r->h=lv_obj_get_height(r->card);
        r->y=lv_obj_get_y(r->card);
        if(r->id!=expanded)r->target=ROW_HEIGHT;
        if(r==opening){
            // The first lines should stay visible even on the last row.
            scroll=LV_CLAMP(y+LV_MIN(r->target,INBOX_HEIGHT)-INBOX_HEIGHT,scroll,y);
        }
        y+=r->target+ROW_GAP;
    }
    scroll_plan.to=LV_CLAMP(0,scroll,LV_MAX(0,y-ROW_GAP-INBOX_HEIGHT));
    animate_from(list,layout_rows,0,1000,opening?270:205,1200,NULL);
}

// The delete cue is painted below the moving row. Its centre stays inside
// the viewport even when the expanded message is taller than the display.
static lv_area_t trash_area(lv_obj_t *card){
    lv_area_t a,v;lv_obj_get_coords(card,&a);lv_obj_get_coords(list,&v);
    int cy=(LV_MAX(a.y1,v.y1)+LV_MIN(a.y2,v.y2))/2;
    return (lv_area_t){v.x1+14,cy-32,v.x1+77,cy+31};
}
static void delete_cue(lv_event_t *e){
    if(lv_event_get_target_obj(e)!=list)return;
    lv_layer_t *layer=lv_event_get_layer(e);
    for(unsigned i=0;i<NOTICE_LIMIT;i++){
        int x=rows[i].x;
        if(x<=14 || x>=370)continue;
        lv_area_t a=trash_area(rows[i].card);
        int inset=x<=185?LV_MAX(0,12-x/9):(x-185)*32/185;
        lv_area_increase(&a,-inset,-inset);
        lv_draw_rect_dsc_t d;lv_draw_rect_dsc_init(&d);
        d.radius=LV_RADIUS_CIRCLE;d.bg_color=C(0xe43c49);
        lv_draw_rect(layer,&d,&a);
        if(inset<12)draw_glyph(layer,a.x1+32-inset,a.y1+32-inset,TRASH,WHITE);
    }
}
static void row_x(void *o,int32_t x){
    inbox_row *r=lv_obj_get_user_data(o);
    if(r->card!=o || r->x==x)return;
    r->x=x;
    lv_obj_set_x(o,x);
    if(list && lv_obj_get_parent(o)==list){
        lv_area_t a=trash_area(o);
        lv_obj_invalidate_area(list,&a);
    }
}
static void row_ejected(lv_anim_t *a){
    if(!list || lv_obj_get_parent(a->var)!=list)return;
    if(!system_count() || lv_indev_active()){
        request(INBOX);return;
    }
    inbox_row *r=lv_obj_get_user_data(a->var);
    if(r->card!=a->var)return;
    *r=(inbox_row){0};
    lv_obj_delete(a->var);
    reflow(NULL);
}
static void row_drag(lv_event_t *e){
    lv_obj_t *o=lv_event_get_current_target_obj(e);
    inbox_row *r=lv_obj_get_user_data(o);
    if(!list || o!=r->card || alert_active() || notice_locked() || !notices_find(r->id))return;
    lv_event_code_t code=lv_event_get_code(e);
    if(code==LV_EVENT_INDEV_RESET || code==LV_EVENT_PRESS_LOST || code==LV_EVENT_RELEASED){
        int x=r->x;
        if(x>0 && code==LV_EVENT_RELEASED)gesture_block();
        if(x>0)animate_ui(o,row_x,x,0,155+x/4);
        return;
    }
    lv_indev_t *in=lv_indev_active();
    if(!in)return;
    lv_point_t p;lv_indev_get_point(in,&p);
    if(code==LV_EVENT_PRESSED){
        lv_anim_delete(o,row_x);
        swipe_start=p.x-r->x;swipe_y=p.y;
        return;
    }
    if(gesture_navigating() || lv_indev_get_scroll_obj(in))return;
    int dx=p.x-swipe_start;
    if(!r->x && (swipe_start<20 || dx<12 || dx<LV_ABS(p.y-swipe_y)))return;
    gesture_block();
    row_x(o,LV_CLAMP(0,dx,370));
    if(dx>185){
        // Commit at the original threshold. An interrupt can cancel the
        // visuals, never the local removal or the single iPhone dismissal.
        if(expanded==r->id)expanded=0;
        user_delete(r->id);
        lv_indev_wait_release(in);
        lv_obj_remove_flag(o,LV_OBJ_FLAG_CLICKABLE);
        int from=LV_MIN(dx,370);
        animate_from(o,row_x,from,370,135,(370-from)*7/4,row_ejected);
    }
}
static void cancel_clear(void){
    if(confirm_timer)lv_timer_delete(confirm_timer);
    confirm_timer=NULL;clear_count=0;
}
static void clear_symbol(bool moving){
    if(!clear_button)return;
    lv_obj_clean(clear_button);
    glyph(clear_button,11,9,clear_count?CHECKMARK:TRASH,clear_count?0xff5348:WHITE);
    if(moving)animate_ui(lv_obj_get_child(clear_button,0),animate_y,20,9,145);
}
static void timeout_clear(lv_timer_t *t){
    (void)t;cancel_clear();
    if(list && watch_current()==INBOX)clear_symbol(true);
}
static void scroll_finished(lv_event_t *e){
    (void)e;
    if(list && new_hint && lv_obj_get_scroll_y(list)<=0){
        new_count=0;lv_obj_add_flag(new_hint,LV_OBJ_FLAG_HIDDEN);
    }
}
static void inbox(lv_obj_t *parent){
    new_hint=clear_button=NULL;
    memset(rows,0,sizeof rows);
    left(parent,22,60,140,UI_BODY,WHITE,"通知中心");
    if(notice_locked() || !system_count()){
        label(parent,0,230,W,UI_BODY,GRAY,notice_locked()?"已锁定":"暂无通知");
        appearing=false;cancel_clear();return;
    }
    clear_button=ui_surface(parent,333,48,57,53,14,0,REMOVE_ALL,false);
    clear_symbol(false);
    if(new_count){
        lv_obj_t *p=ui_surface(parent,155,48,175,53,14,0,TOP,false);
        new_hint=p;
        lv_label_set_text_fmt(label(p,0,16,175,UI_META,SKY,""),"↑ %u 条新通知",new_count);
    }
    list=box(parent,20,108,370,INBOX_HEIGHT,0,0);
    lv_obj_add_flag(list,LV_OBJ_FLAG_SCROLLABLE|LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_add_event_cb(list,scroll_finished,LV_EVENT_SCROLL_END,NULL);
    lv_obj_add_event_cb(list,manual_scroll,LV_EVENT_PRESSED,NULL);
    lv_obj_add_event_cb(list,delete_cue,LV_EVENT_DRAW_MAIN,NULL);
    lv_obj_set_scroll_dir(list,LV_DIR_VER);lv_obj_set_scrollbar_mode(list,LV_SCROLLBAR_MODE_OFF);
    int y=0;
    for(unsigned i=0;i<system_count();i++){
        const notice *n=notice_at(i);
        notice_card(list,n,y,ROW_FIRST+i,n->id==expanded);
        if(appearing)rows[i].y-=ROW_PITCH;
        y+=rows[i].target+ROW_GAP;
    }
    lv_obj_update_layout(list);
    lv_obj_scroll_to_y(list,LV_CLAMP(0,inbox_y,LV_MAX(0,y-INBOX_HEIGHT-ROW_GAP)),LV_ANIM_OFF);
    if(appearing){
        appearing=scroll_plan.follow=false;
        animate_ui(list,layout_rows,0,1000,235);
    }
}

// A small viewport below the status bar keeps a sliding banner clear of it.
static void banner_clear(void){
    if(banner_timer)lv_timer_delete(banner_timer);
    banner_timer=NULL;
    if(banner)lv_obj_delete(lv_obj_get_parent(banner));
    banner=NULL;low=false;banner_id=waiting_id=0;
}
void hide_banner(void){banner_clear();}
static void show_banner(unsigned id);
static void banner_done(lv_anim_t *a){
    (void)a;
    unsigned next=waiting_id;banner_clear();
    if(next)show_banner(next);
}
static void expire_banner(lv_timer_t *t){
    if(!banner || !t)return;
    lv_timer_delete(t);banner_timer=NULL;
    lv_obj_remove_flag(banner,LV_OBJ_FLAG_CLICKABLE);
    int start=lv_obj_get_y(banner),end=-lv_obj_get_height(banner);
    animate_from(banner,animate_y,start,end,155,end-start,banner_done);
}
static void banner_drag(lv_event_t *e){
    static int anchor,initial;
    if(!banner_timer || lv_event_get_current_target_obj(e)!=banner)return;
    lv_event_code_t code=lv_event_get_code(e);
    lv_indev_t *in=lv_indev_active();
    if(in && (code==LV_EVENT_PRESSED || code==LV_EVENT_PRESSING)){
        lv_point_t p;lv_indev_get_point(in,&p);
        if(code==LV_EVENT_PRESSED){
            pressed_banner=banner_id;initial=lv_obj_get_y(banner);anchor=p.y-initial;
            lv_anim_delete(banner,animate_y);
            lv_timer_pause(banner_timer);
        }else lv_obj_set_y(banner,LV_CLAMP(-ROW_HEIGHT,p.y-anchor,0));
        return;
    }
    int y=lv_obj_get_y(banner);
    if(code==LV_EVENT_RELEASED && y<=initial-38){expire_banner(banner_timer);return;}
    animate_ui(banner,animate_y,y,0,165);
    lv_timer_resume(banner_timer);
}
static void show_banner(unsigned id){
    if(id && low){waiting_id=id;return;}
    bool replacing=id && banner_id;
    unsigned next=id?0:banner_id;
    banner_clear();
    if(watch_asleep() || alert_active())return;
    const notice *n=id?notices_find(id):NULL;
    if(id && (!n || opt.dnd || notice_locked() || watch_current()==HOME || watch_current()==INBOX))return;
    int height=id?ROW_HEIGHT:64;
    lv_obj_t *clip=box(lv_layer_top(),20,48,370,height,0,0);
    lv_obj_set_style_bg_opa(clip,LV_OPA_TRANSP,0);
    if(id){
        banner=notice_card(clip,n,0,BANNER,false);banner_id=id;
        lv_obj_add_event_cb(banner,banner_drag,LV_EVENT_PRESSED,NULL);
        lv_obj_add_event_cb(banner,banner_drag,LV_EVENT_PRESSING,NULL);
        lv_obj_add_event_cb(banner,banner_drag,LV_EVENT_RELEASED,NULL);
        lv_obj_add_event_cb(banner,banner_drag,LV_EVENT_PRESS_LOST,NULL);
        lv_obj_add_event_cb(banner,banner_drag,LV_EVENT_INDEV_RESET,NULL);
    }else{
        low=true;waiting_id=next;
        banner=box(clip,0,0,370,64,22,PANEL);
        label(banner,0,18,370,UI_BODY,0xffac4a,"电量低");
    }
    animate_ui(banner,animate_y,replacing?-18:-height,0,replacing?150:215);
    banner_timer=lv_timer_create(expire_banner,3000,NULL);
    if(!banner_timer)banner_clear();
}
void low_banner(void){show_banner(0);}
static void arrival_changed(bool invalidate){
#ifdef WATCH206_MQTT
    mq_home_hint();
    if(watch_current()==CODEX && !data.demo && !watch_asleep()){
        if(notice_locked() && mq_reading && !alert_active()){mq_close();pop_detail();}
        else if(!mq_reading)mq_codex_update();
    }
#endif
    if(invalidate || notice_locked() || preview_status.bar)invalidate_history();
    bool fresh=seen!=notice_arrival();seen=notice_arrival();
#ifdef ESP_PLATFORM
    // Handle arrivals before the sleeping screen skips visual updates.
    const notice *incoming=fresh?notices_find(seen):NULL;
    if(incoming){
        extern void board_vibrate(void);
        bool due=incoming->kind==NOTICE_TIMER || incoming->kind==NOTICE_ALARM;
        if(due || (!opt.dnd && !notice_locked() && !alert_active() &&
                   (incoming->kind!=NOTICE_PHONE || opt.bt)))board_vibrate();
    }
#endif
    if(watch_asleep() || !live_status.bar)return;
    status_update(POWER);
    if(!low && banner && (notice_locked() || opt.dnd || !notices_find(banner_id)))banner_clear();
    if(invalidate && !fresh && banner_id && banner){
        notice *n=notices_find(banner_id);
        if(n){
            lv_obj_clean(banner);fill_notice(banner,n,false);
        }
    }
    if(watch_current()==INBOX){
        // An alert can defer the page refresh. Never leave the previous
        // private rows visible underneath its compact sheet.
        if(list && (notice_locked() || (invalidate && alert_active())))
            lv_obj_add_flag(list,LV_OBJ_FLAG_HIDDEN);
        if(notice_locked()){expanded=0;cancel_clear();}
        appearing=fresh && list && lv_obj_get_scroll_y(list)<=0;
        if(fresh && list && lv_obj_get_scroll_y(list)>0){
            new_count++;insert_offset+=ROW_PITCH;
        }
        request(INBOX);
    }else if(fresh && notice_at(0) && notice_at(0)->kind!=NOTICE_ALARM && notice_at(0)->kind!=NOTICE_TIMER)show_banner(seen);
}
void shell_open_summary(unsigned id){
    if(notice_locked())return;
    notice *n=notices_find(id);if(!n)return;
    expanded=id;n->read=true;inbox_y=0;
    for(unsigned i=0;i<system_count() && notice_at(i)->id!=id;i++)inbox_y+=ROW_PITCH;
    if(!low)banner_clear();
    watch_show(INBOX);
}
void shell_leave(watch_page next){
    if(next==HOME)grid_y=0;
#ifdef WATCH206_MQTT
    if(mq_hint){lv_obj_delete(mq_hint);mq_hint=NULL;}
    mq_edit=NULL;
    if(next!=CODEX)mq_reading=0;
    if(next!=SETTINGS)mq_network=mq_details=false;
    if(next!=CODEX && (next!=SETTINGS || section!=MQ_OPEN))mq_confirm=false;
#endif
#ifdef WATCH206_IOS
    if(next!=SETTINGS)confirm_phone=false;
#endif
#ifdef WATCH206_WIRELESS
    password_field=password_hint=NULL;
    if(next!=SETTINGS)selected_ap[0]=0;
#endif
    if(list)inbox_y=lv_obj_get_scroll_y(list)+insert_offset;
    insert_offset=0;
    list=NULL;live_status=(status_bar){0};
    if(next!=INBOX){expanded=0;new_count=0;inbox_y=0;appearing=false;cancel_clear();}
    if((next==HOME || next==INBOX) && !low)banner_clear();
    if(next!=SETTINGS && next!=PICKER && next!=INBOX)section=0;
}
// Only HOME can stage a sibling. Its own status bar, subscriptions and
// active list must remain untouched until the gesture actually commits.
void shell_prepare(watch_page page,lv_obj_t *parent){
    if(page==CONTROL)controls(parent);
    else if(page==INBOX){
        inbox(parent);
        preview_list=list;list=NULL;
    }else{
        build_deck(parent,page==LAUNCHER);
        if(page==CARDS)shell_update(ALL);
    }
    status_create(&preview_status,parent,false);
}
void shell_discard(void){
    preview_status=(status_bar){0};
    preview_list=NULL;
    memset(&view,0,sizeof view);
}
void shell_intro(watch_page from,watch_page to){
    (void)from;
    if(preview_status.bar){
        live_status=preview_status;
        preview_status=(status_bar){0};
        if(to==CARDS){subscribe(view.events);shell_update(ALL);}
        if(to==INBOX){list=preview_list;preview_list=NULL;}
    }else status_create(&live_status,root,to==HOME);
    seen=notice_arrival();
#ifdef WATCH206_MQTT
    mq_home_hint();
#endif
}
bool settings_back(void){
    if(watch_current()!=SETTINGS || !section)return false;
#ifdef WATCH206_IOS
    confirm_phone=false;
#endif
#ifdef WATCH206_WIRELESS
    if(selected_ap[0]){selected_ap[0]=0;watch_show(SETTINGS);return true;}
#endif
    if(section==TIMEOUT && battery_timeout_open){battery_timeout_open=false;section=BAT_SETTINGS;watch_show(SETTINGS);return true;}
    section=0;
    if(origin==SETTINGS)pop_detail();else watch_show(origin);
    return true;
}
void shell_mount(void){
    switch(watch_current()){
    case CONTROL:controls(root);break;
    case SETTINGS:settings();break;
    case CARDS:deck_create();break;
    default:inbox(root);break;
    }
}
void shell_command(int action){
#ifdef WATCH206_WIRELESS
    if(wireless_action(action))return;
#endif
    if(action==ALERT_OK || action==ALERT_END){alert_action(action);return;}
    if(action==BANNER){shell_open_summary(pressed_banner);return;}
    if(action>=VISIBLE && action<VISIBLE+7){deck.mask^=1<<(action-VISIBLE);save_deck();}
    else if(action>=CHOICE && action<CHOICE+4){
        if(section==TIMEOUT)opt.timeout=action-CHOICE;
        else if(section==THEME)opt.theme=action-CHOICE;
        system_input();settings_back();return;
    }else if(action>=ROW_FIRST && action<ROW_FIRST+NOTICE_LIMIT){
        if(notice_locked() || watch_current()!=INBOX)return;
        inbox_row *r=&rows[action-ROW_FIRST];
        notice *n=notices_find(r->id);
        if(!n || !list || !r->card){watch_show(INBOX);return;}
        if(expanded==n->id){
            int dest=targets[n->kind];
            if(dest>=0)shell_open_app(dest);
            else{
                lv_obj_t *p=box(root,66,407,278,55,20,UI_TRACK);
                label(p,0,15,278,UI_BODY,WHITE,"此通知仅供查看");lv_obj_delete_delayed(p,1600);
            }
            return;
        }
        n->read=true;expanded=n->id;
        if(appearing || insert_offset){watch_show(INBOX);return;}
        lv_obj_clean(r->card);
        r->target=fill_notice(r->card,n,true);r->detailed=true;
        reflow(r);
        return;
    }else switch(action){
#ifndef WATCH206_WIRELESS
    case WIFI:deck.wifi=!deck.wifi;names[0][0]=0;save_deck();break;
    case RADIO:opt.bt=!opt.bt;names[1][0]=0;notices_connect(opt.bt && data.demo);break;
#endif
    case DND:opt.dnd=!opt.dnd;if(opt.dnd){invalidate_history();if(!low)banner_clear();}break;
#ifdef WATCH206_DAILY
    case MOTION:raise_enabled=!raise_enabled;break;
    case LOWER_WRIST:lower_enabled=!lower_enabled;break;
#endif
    case SAVE_POWER:opt.saver=!opt.saver;system_input();break;
    case BAT_TIMEOUT:battery_timeout_open=true;section=TIMEOUT;watch_show(SETTINGS);return;
    case BAT_MONITOR:battery_monitor_enable(!battery_monitor_requested(),svc_mono_ms());watch_show(SETTINGS);return;
    case BAT_INTERVAL:battery_monitor_cycle_interval();watch_show(SETTINGS);return;
    case BAT_AOD:{uint8_t v=!power_aod_enabled();power_aod(v);svc_write(29,&v,1);watch_show(SETTINGS);return;}
    case BAT_SETTINGS:
        battery_timeout_open=false;origin=watch_current();section=action;
        if(origin==SETTINGS)push_detail(SETTINGS);else watch_show(SETTINGS);
        return;
    case SET_WIFI:case SET_BT:case TIMEOUT:case THEME:case MANAGE:
        origin=watch_current();section=action;
        if(origin==SETTINGS)push_detail(SETTINGS);else watch_show(SETTINGS);
        return;
    case TOP:
        scroll_plan.follow=false;new_count=0;
        if(new_hint)lv_obj_add_flag(new_hint,LV_OBJ_FLAG_HIDDEN);
        if(list)lv_obj_scroll_to_y(list,0,LV_ANIM_ON);
        return;
    case REMOVE_ALL:
        if(notice_locked())return;
        if(!clear_count){
            clear_count=system_count();
            for(unsigned i=0;i<clear_count;i++)clear_ids[i]=notice_at(i)->id;
            confirm_timer=lv_timer_create(timeout_clear,3000,NULL);
            if(!confirm_timer)cancel_clear();
            clear_symbol(true);return;
        }else{
            for(unsigned i=0;i<clear_count;i++)user_delete(clear_ids[i]);
            cancel_clear();new_count=0;
        }
        break;
    default:return;
    }
    if(!deck_refresh(action))watch_show(watch_current());
}
