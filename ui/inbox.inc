static void user_delete(unsigned id){
#ifdef WATCH206_IOS
    extern void ios_dismiss(uint32_t token);
    const notice *n=notices_find(id);
    if(n && n->kind==NOTICE_PHONE && n->dismiss_token && opt.bt && !notice_locked())
        ios_dismiss(n->dismiss_token);
#endif
    notices_delete(id);
}
static unsigned expanded,rows[NOTICE_LIMIT],clear_ids[NOTICE_LIMIT],clear_count,new_count,seen;
static int inbox_y,swipe_start,swipe_y,insert_offset;
static lv_obj_t *list,*banner,*new_hint;
static lv_timer_t *confirm_timer,*banner_timer;
static unsigned banner_id,waiting_id,pressed_banner;
static void banner_down(lv_event_t *e){(void)e;pressed_banner=banner_id;}
static bool low,removed,appearing;
static unsigned opening,closing;
static int old_height;
static void grow_row(void *o,int32_t h){lv_obj_set_height(o,h);}
static void animate_y(void *o,int32_t y){lv_obj_set_y(o,y);}
static void animate_x(void *o,int32_t x){lv_obj_set_x(o,x);}
static void row_drag(lv_event_t *e){
    lv_obj_t *o=lv_event_get_current_target_obj(e);
    lv_point_t p;lv_indev_get_point(lv_indev_active(),&p);
    if(lv_event_get_code(e)==LV_EVENT_PRESSED){swipe_start=p.x;swipe_y=p.y;removed=false;return;}
    if(removed || swipe_start<20 || gesture_navigating())return;
    int dx=p.x-swipe_start;
    if(lv_event_get_code(e)==LV_EVENT_RELEASED){
        if(lv_obj_get_x(o)>0)animate_ui(o,animate_x,lv_obj_get_x(o),0,160);
        return;
    }
    if(lv_indev_get_scroll_obj(lv_indev_active()) || (lv_obj_get_x(o)==0 && (dx<12 || dx<LV_ABS(p.y-swipe_y))))return;
    gesture_block();lv_obj_set_x(o,LV_MAX(0,dx));
    if(dx>185){
        removed=true;user_delete((unsigned)(uintptr_t)lv_event_get_user_data(e));
        lv_indev_wait_release(lv_indev_active());request(INBOX);
    }
}
lv_obj_t *notice_card(lv_obj_t *parent,const notice *n,int y,int action,bool expand){
    unsigned k=n->scheduled?NOTICE_CALENDAR:n->kind,col=colors[k];
    const lv_font_t *text_font=UI_BODY,*source_font=UI_META;
#ifdef WATCH206_IOS
    if(n->kind==NOTICE_PHONE)text_font=source_font=&wrist_21;
#endif
    lv_obj_t *p=ui_surface(parent,0,y,370,108,16,PANEL,action,false);
    glyph(p,14,11,targets[k]<0?100+(int)k:targets[k],col);
    ui_line(p,58,18,190,source_font,col,notice_source(n),LV_TEXT_ALIGN_LEFT);
    char stamp[16];snprintf(stamp,sizeof stamp,"%02u:%02u",n->h,n->m);
    label(p,274,18,82,UI_META,GRAY,stamp);
    if(!n->read)box(p,258,24,10,10,5,col);
    if(!expand)ui_line(p,20,59,330,text_font,WHITE,headline(n),LV_TEXT_ALIGN_LEFT);
    else{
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
        lv_obj_update_layout(text);lv_obj_set_height(p,top+lv_obj_get_height(text)+20);
    }
    if(action>=ROW_FIRST){
        void *id=(void*)(uintptr_t)n->id;
        lv_obj_add_event_cb(p,row_drag,LV_EVENT_PRESSED,id);
        lv_obj_add_event_cb(p,row_drag,LV_EVENT_PRESSING,id);
        lv_obj_add_event_cb(p,row_drag,LV_EVENT_RELEASED,id);
    }
    return p;
}
static void cancel_clear(void){
    if(confirm_timer)lv_timer_delete(confirm_timer);
    confirm_timer=NULL;clear_count=0;
}
static void timeout_clear(lv_timer_t *t){
    (void)t;cancel_clear();if(watch_current()==INBOX)request(INBOX);
}
static void scroll_finished(lv_event_t *e){
    (void)e;
    if(list && new_hint && lv_obj_get_scroll_y(list)<=0){
        new_count=0;lv_obj_add_flag(new_hint,LV_OBJ_FLAG_HIDDEN);
    }
}
static void inbox(void){
    new_hint=NULL;
    left(root,22,60,140,UI_BODY,WHITE,"通知中心");
    if(notice_locked() || !system_count()){
        label(root,0,230,W,UI_BODY,GRAY,notice_locked()?"已锁定":"暂无通知");
        cancel_clear();return;
    }
    lv_obj_t *clear=ui_surface(root,333,48,57,53,14,0,REMOVE_ALL,false);
    glyph(clear,11,9,clear_count?CHECKMARK:TRASH,clear_count?0xff5348:WHITE);
    if(new_count){
        lv_obj_t *p=ui_surface(root,155,48,175,53,14,0,TOP,false);
        new_hint=p;
        lv_label_set_text_fmt(label(p,0,16,175,UI_META,SKY,""),"↑ %u 条新通知",new_count);
    }
    list=box(root,20,108,370,366,0,0);
    lv_obj_add_flag(list,LV_OBJ_FLAG_SCROLLABLE|LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_add_event_cb(list,scroll_finished,LV_EVENT_SCROLL_END,NULL);
    lv_obj_set_scroll_dir(list,LV_DIR_VER);lv_obj_set_scrollbar_mode(list,LV_SCROLLBAR_MODE_OFF);
    int y=0,delta=appearing?120:0;
    for(unsigned i=0;i<system_count();i++){
        const notice *n=notice_at(i);rows[i]=n->id;
        lv_obj_t *row=notice_card(list,n,y,ROW_FIRST+i,n->id==expanded);
        lv_obj_update_layout(row);
        if(delta)animate_ui(row,animate_y,y-delta,y,300);
        int height=lv_obj_get_height(row);
        if(opening==n->id){
            animate_ui(row,grow_row,108,height,300);
            delta+=height-108;
        }else if(closing==n->id){
            animate_ui(row,grow_row,old_height,108,300);
            delta-=old_height-108;
        }
        y+=height+12;
    }
    appearing=false;opening=closing=0;
    lv_obj_update_layout(list);
    lv_obj_scroll_to_y(list,LV_CLAMP(0,inbox_y,LV_MAX(0,y-378)),LV_ANIM_OFF);
}
static void banner_clear(void){
    if(banner_timer)lv_timer_delete(banner_timer);
    if(banner)lv_obj_delete(banner);
    banner=NULL;banner_timer=NULL;low=false;banner_id=waiting_id=0;
}
void hide_banner(void){banner_clear();}
static void show_banner(unsigned id);
static void expire_banner(lv_timer_t *t){
    (void)t;unsigned next=waiting_id;banner_clear();
    if(next)show_banner(next);
}
static void show_banner(unsigned id){
    if(id && low){waiting_id=id;return;}
    bool replacing=id && banner_id;
    unsigned next=id?0:banner_id;
    banner_clear();
    if(watch_asleep() || alert_active())return;
    if(id){
        notice *n=notices_find(id);
        if(!n || opt.dnd || notice_locked() || watch_current()==HOME || watch_current()==INBOX)return;
        banner=notice_card(lv_layer_top(),n,48,BANNER,false);banner_id=id;
        lv_obj_add_event_cb(banner,banner_down,LV_EVENT_PRESSED,NULL);
    }else{
        low=true;waiting_id=next;
        banner=box(lv_layer_top(),20,48,370,64,16,PANEL);
        label(banner,0,18,370,UI_BODY,0xffac4a,"电量低");
    }
    lv_obj_set_x(banner,20);if(!replacing)animate_ui(banner,animate_y,68,48,160);
    banner_timer=lv_timer_create(expire_banner,replacing?3000:3160,NULL);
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
    if(invalidate || notice_locked())invalidate_history();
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
    if(watch_asleep() || !bar)return;
    status_update(POWER);
    if(!low && banner && (notice_locked() || opt.dnd || !notices_find(banner_id)))banner_clear();
    if(invalidate && !fresh && banner_id && banner){
        notice *n=notices_find(banner_id);
        if(n){
            lv_obj_delete(banner);
            banner=notice_card(lv_layer_top(),n,48,BANNER,false);
            lv_obj_set_x(banner,20);lv_obj_add_event_cb(banner,banner_down,LV_EVENT_PRESSED,NULL);
        }
    }
    if(watch_current()==INBOX){
        if(notice_locked()){expanded=0;cancel_clear();}
        appearing=fresh && list && lv_obj_get_scroll_y(list)<=0;
        if(fresh && list && lv_obj_get_scroll_y(list)>0){
            new_count++;insert_offset+=120;
        }
        request(INBOX);
    }else if(fresh && notice_at(0) && notice_at(0)->kind!=NOTICE_ALARM && notice_at(0)->kind!=NOTICE_TIMER)show_banner(seen);
}
void shell_open_summary(unsigned id){
    if(notice_locked())return;
    notice *n=notices_find(id);if(!n)return;
    expanded=id;n->read=true;inbox_y=0;
    for(unsigned i=0;i<system_count() && notice_at(i)->id!=id;i++)inbox_y+=120;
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
    list=NULL;bar=NULL;
    if(next!=INBOX){expanded=0;new_count=0;inbox_y=0;cancel_clear();}
    if((next==HOME || next==INBOX) && !low)banner_clear();
    if(next!=SETTINGS && next!=PICKER && next!=INBOX)section=0;
}
void shell_intro(watch_page from,watch_page to){
    (void)from;(void)to;status_create();seen=notice_arrival();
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
    section=0;
    if(origin==SETTINGS)pop_detail();else watch_show(origin);
    return true;
}
void shell_mount(void){
    switch(watch_current()){
    case CONTROL:controls();break;
    case SETTINGS:settings();break;
    case CARDS:deck_create();break;
    default:inbox();break;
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
        notice *n=notices_find(rows[action-ROW_FIRST]);if(!n)return;
        if(expanded==n->id){
            int dest=targets[n->kind];
            if(dest>=0)shell_open_app(dest);
            else{
                lv_obj_t *p=box(root,66,407,278,55,20,UI_TRACK);
                label(p,0,15,278,UI_BODY,WHITE,"此通知仅供查看");lv_obj_delete_delayed(p,1600);
            }
            return;
        }
        closing=expanded;opening=n->id;old_height=108;
        for(unsigned i=0;list && i<lv_obj_get_child_count(list);i++)
            if(rows[i]==closing)old_height=lv_obj_get_height(lv_obj_get_child(list,i));
        n->read=true;expanded=n->id;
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
    case SET_WIFI:case SET_BT:case TIMEOUT:case THEME:case MANAGE:
        origin=watch_current();section=action;
        if(origin==SETTINGS)push_detail(SETTINGS);else watch_show(SETTINGS);
        return;
    case TOP:
        new_count=0;
        if(new_hint)lv_obj_add_flag(new_hint,LV_OBJ_FLAG_HIDDEN);
        if(list)lv_obj_scroll_to_y(list,0,LV_ANIM_ON);
        return;
    case REMOVE_ALL:
        if(notice_locked())return;
        if(!clear_count){
            clear_count=system_count();
            for(unsigned i=0;i<clear_count;i++)clear_ids[i]=notice_at(i)->id;
            confirm_timer=lv_timer_create(timeout_clear,3000,NULL);
        }else{
            for(unsigned i=0;i<clear_count;i++)user_delete(clear_ids[i]);
            cancel_clear();new_count=0;
        }
        break;
    default:return;
    }
    watch_show(watch_current());
}
