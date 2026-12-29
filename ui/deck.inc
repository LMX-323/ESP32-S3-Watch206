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
static lv_obj_t *bar,*radio_icons[2],*cell,*charge,*number,*local_time;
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
    if(watch_asleep() || !bar)return;
    status_update(POWER);
    if(watch_current()==CONTROL || watch_current()==SETTINGS)request(watch_current());
}
static void battery_text(unsigned level){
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
    lv_label_set_text(number,buf);
    lv_obj_set_pos(number,(41-l-r)/2,(23-t-b)/2);
}
void status_update(unsigned mask){
    if(!bar || watch_asleep())return;
    if(local_time && (mask&MINUTE))lv_label_set_text_fmt(local_time,"%02d:%02d",data.hour,data.minute);
    if(!(mask&POWER))return;
    for(int i=0;i<2;i++){
        lv_obj_set_flag(radio_icons[i],LV_OBJ_FLAG_HIDDEN,!enabled(i));
        lv_obj_set_style_text_color(radio_icons[i],C(connected(i)?WHITE:UI_DIM),0);
    }
    unsigned v=data.battery<=100?data.battery:0;
    lv_obj_set_width(charge,(40*v+50)/100);
    lv_obj_set_style_bg_color(charge,C(v<=15?0xffac4a:opt.saver?0xffd456:0xd0d7dd),0);
    battery_text(data.battery);
}
void status_front(void){if(bar)lv_obj_move_foreground(bar);}
void status_clock(bool show){
    if(!bar)return;
    if(!local_time && show){
        local_time=left(bar,STATUS_INSET,15,120,UI_META,WHITE,"");
        status_update(MINUTE);
    }
    if(local_time)lv_obj_set_flag(local_time,LV_OBJ_FLAG_HIDDEN,!show);
}
lv_point_t status_clock_origin(void){
    // Match the transform pivot of the returning dial_126 label.
    if(!local_time)return (lv_point_t){0,0};
    lv_area_t a;lv_obj_get_coords(local_time,&a);
    const char *text=lv_label_get_text(local_time);
    lv_point_t extent;
    lv_text_get_size(&extent,text,UI_META,0,0,LV_COORD_MAX,LV_TEXT_FLAG_NONE);
    return (lv_point_t){a.x1+extent.x/2-W/2,a.y1+UI_META->line_height/2-46};
}
static void status_create(void){
    bool home=watch_current()==HOME;
    bar=box(root,0,home && watch_face()==4?11:0,W,47,0,0);
#ifdef WATCH206_MUSIC
    if(watch_current()==MUSIC && music_fullscreen())lv_obj_set_style_bg_opa(bar,0,0);
    else
#endif
    if(home)lv_obj_set_style_bg_opa(bar,0,0);
    else lv_obj_set_style_pad_top(bar,6,0);
    local_time=NULL;
    status_clock(!home);
    for(int i=0;i<2;i++){
        glyph(bar,CELL_X-73+i*34,9,i?RADIO:WIFI,WHITE);
        radio_icons[i]=lv_obj_get_child(bar,-1);
    }
    cell=box(bar,CELL_X,15,40,22,6,0x969fa8);
    lv_obj_set_style_clip_corner(cell,true,0);
    charge=box(cell,0,0,0,22,0,0);
    box(bar,CELL_X+42,21,3,10,2,0x969fa8);
    number=left(cell,0,0,40,&metric_17,0,"");
    status_update(ALL);
}
static void brightness(lv_event_t *e){
    static int start,value,start_y,axis;
    lv_point_t p;lv_indev_get_point(lv_indev_active(),&p);
    if(lv_event_get_code(e)==LV_EVENT_PRESSED){start=p.x;start_y=p.y;axis=0;value=opt.brightness;return;}
    if(!axis && LV_MAX(LV_ABS(p.x-start),LV_ABS(p.y-start_y))>=6)
        axis=LV_ABS(p.x-start)>LV_ABS(p.y-start_y)?1:2;
    if(axis!=1)return;
    int next=LV_CLAMP(10,value+(p.x-start)*90/310,100);
    if(next==(int)opt.brightness)return;
    opt.brightness=next;
    lv_obj_set_width(slider_fill,60+310*(opt.brightness-10)/90);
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
    if(v==system_volume())return;
    atomic_store(&master_volume,v);
    lv_obj_set_width(speaker_fill,60+310*v/100);
    lv_obj_invalidate(speaker_icon);
}
#endif
static void manage_radio(lv_event_t *e){
    if(!gesture_cancelled())request((int)(intptr_t)lv_event_get_user_data(e));
}
static void marquee(void *o,int32_t elapsed){
    int distance=lv_obj_get_width(o)-154,travel=distance*30;
    int x=LV_CLAMP(0,elapsed-600,travel);
    int fade=LV_CLAMP(0,elapsed-travel-1200,240);
    if(fade>=120)x=0;
    lv_obj_set_x(o,-x/30);
    lv_obj_set_style_text_opa(o,LV_ABS(120-fade)*255/120,0);
}
static void radio_name(lv_obj_t *p,int i,int y,int tile_width,unsigned color){
    lv_obj_t *clip=box(p,(tile_width-154)/2,y,154,26,0,0);
    lv_obj_set_style_bg_opa(clip,0,0);
    lv_obj_t *text=label(clip,0,0,LV_SIZE_CONTENT,connection_font(),color,connection(i));
    lv_obj_update_layout(text);
    int width=lv_obj_get_width(text);
    if(width<=154){lv_obj_set_x(text,(154-width)/2);return;}
    int duration=(width-154)*30+1440;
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
static void controls(void){
    lv_obj_t *track=box(root,20,56,370,60,30,PANEL);
    slider_fill=box(track,0,0,60+310*(opt.brightness-10)/90,60,30,UI_LIGHT);
    glyph(track,13,13,SUN,DARK);
    lv_obj_add_flag(track,LV_OBJ_FLAG_CLICKABLE|LV_OBJ_FLAG_PRESS_LOCK|LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_add_event_cb(track,brightness,LV_EVENT_PRESSED,NULL);
    lv_obj_add_event_cb(track,brightness,LV_EVENT_PRESSING,NULL);
#ifdef WATCH206_MUSIC
    lv_obj_t *sound=box(root,20,126,370,60,30,PANEL);
    speaker_fill=box(sound,0,0,60+310*system_volume()/100,60,30,UI_LIGHT);
    glyph(sound,13,13,SPEAKER_ICON,DARK);
    speaker_icon=lv_obj_get_child(sound,-1);
    lv_obj_add_flag(sound,LV_OBJ_FLAG_CLICKABLE|LV_OBJ_FLAG_PRESS_LOCK|LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_add_event_cb(sound,adjust_volume,LV_EVENT_PRESSED,NULL);
    lv_obj_add_event_cb(sound,adjust_volume,LV_EVENT_PRESSING,NULL);
    lv_obj_add_event_cb(sound,adjust_volume,LV_EVENT_RELEASED,NULL);
    lv_obj_add_event_cb(sound,adjust_volume,LV_EVENT_PRESS_LOST,NULL);
    const int top_y=196,height=135,width=180;
#else
    const int top_y=126,height=174,width=174;
#endif
    const int ids[]={WIFI,RADIO,DND,SAVE_POWER};
    const bool on[]={deck.wifi,opt.bt,opt.dnd,opt.saver};
    const char *titles[]={"Wi-Fi","蓝牙","勿扰","省电"};
    for(int i=0;i<4;i++){
        unsigned ink=on[i]?DARK:WHITE;
        lv_obj_t *p=ui_surface(root,20+i%2*190,top_y+i/2*(height+10),width,height,24,on[i]?SKY:PANEL,ids[i],on[i]);
        // Center the entire stack. The label and scrolling status share the
        // same anchors for all connection states, including an empty SSID.
        bool has_status=i<2;
#ifdef WATCH206_MUSIC
        int top=(height-(has_status?98:70))/2;
        glyph(p,(width-35)/2,top,ids[i],ink);
        label(p,0,top+41,width,UI_BODY,ink,titles[i]);
        if(i==3 && opt.saver)label(p,0,top+73,width,UI_META,ink,"45% / 15 秒");
        int status_y=top+73;
#else
        int top=(height-(has_status?100:78))/2;
        lv_obj_t *icon=box(p,59,top+20-28,56,56,0,0);
        lv_obj_set_style_bg_opa(icon,0,0);
        lv_obj_set_style_text_color(icon,C(ink),0);
        lv_obj_add_event_cb(icon,control_symbol,LV_EVENT_DRAW_MAIN,(void*)(intptr_t)ids[i]);
        label(p,0,top+(has_status?51:57),174,UI_BODY,ink,titles[i]);
        int status_y=top+83;
#endif
        if(has_status){
            lv_obj_add_event_cb(p,manage_radio,LV_EVENT_LONG_PRESSED,(void*)(intptr_t)(SET_WIFI+i));
            radio_name(p,i,status_y,width,on[i]?ink:GRAY);
        }
    }
}
#ifdef WATCH206_DAILY
LV_FONT_DECLARE(gesture_font)
#endif
static void settings(void){
    const char *title[]={"Wi-Fi","蓝牙","自动息屏","主题色","表盘管理","卡片管理"};
    const char *times[]={"常亮","15 秒","30 秒","60 秒"};
    const char *themes[]={"薄荷","淡紫","橙色"};
    const int ids[]={SET_WIFI,SET_BT,TIMEOUT,THEME,PICKER,MANAGE};
    const int icons[]={WIFI,RADIO,TIMER,THEME,PICKER,MANAGE};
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
                const char *v=i<2?connection(i):i==2?times[opt.timeout]:i==3?themes[opt.theme]:"";
                int id=ids[i],icon=icons[i];
                const char *name=title[i];
                const lv_font_t *font=UI_BODY,*vf=i<2?connection_font():UI_META;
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
    ui_header(title[count==7?5:count==4?2:count==3?3:section-SET_WIFI]);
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
            box(row,297,13,54,28,14,on?accent_color():UI_DIM);
            box(row,on?326:300,16,22,22,11,WHITE);
        }else if(on)glyph(row,304,10,CHECKMARK,accent_color());
    }
#ifdef WATCH206_DAILY
    if(section==TIMEOUT){
        for(int i=0;i<2;i++){
            bool on=i?lower_enabled:raise_enabled;
            lv_obj_t *row=ui_surface(root,20,328+60*i,370,54,16,PANEL,i?LOWER_WRIST:MOTION,false);
            ui_line(row,20,15,245,&gesture_font,WHITE,i?"放腕息屏":"抬腕亮屏",LV_TEXT_ALIGN_LEFT);
            box(row,297,13,54,28,14,on?accent_color():UI_DIM);
            box(row,on?326:300,16,22,22,11,WHITE);
        }
    }
#endif
}
static struct {
    lv_obj_t *item[GRID_COUNT],*sub[GRID_COUNT],*value[GRID_COUNT],*list,*thumb;
    int slot[GRID_COUNT],n,held,offset,last,last_delta,top,limit;
    bool grid,brake;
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
void shell_update(unsigned mask){
    (void)mask;
    for(int i=0;i<view.n;i++){
        int id=deck.cards[view.slot[i]];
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
            lv_obj_set_style_text_color(view.value[i],C(value[0]=='-'?GRAY:WHITE),0);break;
        case STOPWATCH:strcpy(sub,chrono_running()?"进行中":"秒表");duration_text(value,chrono_elapsed()/1000);break;
        case POMODORO:strcpy(sub,focus_resting()?"休息":"专注");duration_text(value,(focus_remaining()+999)/1000);break;
        case MONTH_VIEW:snprintf(sub,sizeof sub,"%d 月",data.month);snprintf(value,sizeof value,"%d 日",data.day);break;
        }
        lv_obj_set_style_text_font(view.sub[i],id==ACTIVITY && subtitle_width(sub)>183?UI_META:&card_18,0);
#ifdef WATCH206_MQTT
        if(id==CODEX && !data.demo)lv_obj_set_style_text_font(view.sub[i],&wrist_21,0);
#endif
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
enum { GRID_PITCH=139, GRID_HEIGHT=128, GRID_VIEW=GRID_PITCH*3 };
static int item_x(int i){
    if(!view.grid)return 0;
    return i==view.n-1 && view.n%3==1?127:i%3*127;
}
static int item_y(int i){return view.grid?i/3*GRID_PITCH-grid_y:view.top+i*110-scroll_y;}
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
static void place(void *o,int32_t pos){
    (void)o;
    if(view.grid){
        grid_y=pos;
        if(view.thumb)lv_obj_set_y(view.thumb,198+grid_y*60/view.limit);
    }else scroll_y=pos;
    for(int i=0;i<view.n;i++){
        if(i==view.held)continue;
        int y=item_y(i);
        lv_obj_set_pos(view.item[i],item_x(i),y);
        if(view.grid)continue;
        int cut=LV_CLAMP(0,LV_MAX(-y,y+99-429),99);
        perf_num(view.item[i],LV_STYLE_OPA,255-cut*2);
        perf_num(view.item[i],LV_STYLE_TRANSFORM_ROTATION,(y<0?-1:1)*cut/3);
        perf_scale(view.item[i],256-cut/2);
    }
}
#ifdef WATCH206_MUSIC
// Root gesture handling also covers gaps between icons and the empty last row.
static int press_grid_y;
bool launcher_begin(void){
    if(lv_anim_delete(view.list,place))view.brake=true;
    press_grid_y=grid_y;
    return !press_grid_y;
}
void launcher_scroll(int dy,bool release){
    int pos=LV_CLAMP(0,press_grid_y-dy,view.limit);
    place(NULL,pos);
    if(release){
        int target=LV_CLAMP(0,(pos+GRID_PITCH/2)/GRID_PITCH*GRID_PITCH,view.limit);
        if(pos!=target)animate_ui(view.list,place,pos,target,155);
    }
}
#endif
static void shift_x(void *o,int32_t x){lv_obj_set_style_translate_x(o,x,0);}
static void shift_y(void *o,int32_t y){lv_obj_set_style_translate_y(o,y,0);}
static void reorder(lv_event_t *e){
    lv_event_code_t code=lv_event_get_code(e);
    if(code!=LV_EVENT_PRESSED && code!=LV_EVENT_PRESSING && code!=LV_EVENT_RELEASED && code!=LV_EVENT_LONG_PRESSED)return;
    if(!lv_indev_active())return;
    lv_obj_t *obj=lv_event_get_current_target_obj(e);
    lv_point_t pt;lv_indev_get_point(lv_indev_active(),&pt);
    int i=0;while(i<view.n && view.item[i]!=obj)i++;
    if(i==view.n)return;
    int y=pt.y-57;
    switch(lv_event_get_code(e)){
    case LV_EVENT_PRESSED:
        view.brake=lv_anim_delete(view.list,place);
        view.last=y;view.last_delta=0;

        break;
    case LV_EVENT_LONG_PRESSED:
        if(gesture_cancelled() || view.brake)return;
        gesture_block();view.held=i;view.offset=y-item_y(i);
        lv_obj_move_foreground(obj);
        lv_obj_set_style_transform_scale(obj,view.grid?282:256,0);
        if(view.grid)lv_obj_set_style_bg_color(lv_obj_get_child(obj,0),C(UI_PRESSED),0);
        break;
    case LV_EVENT_PRESSING:
        if(view.held<0){
            if(!view.grid && gesture_cancelled() && !gesture_navigating()){
                if(view.last!=y)view.last_delta=view.last-y;
                place(NULL,LV_CLAMP(0,scroll_y+view.last-y,view.limit));
            }
            if(gesture_cancelled())view.last=y;
            break;
        }
        int *offset=view.grid?&grid_y:&scroll_y;
        *offset=LV_CLAMP(0,*offset+(y<48?(y-48)/4:y>381?(y-381)/4:0),view.limit);
        int to=view.grid?LV_CLAMP(0,(y+grid_y)/GRID_PITCH*3+LV_CLAMP(0,(pt.x-20)/127,2),view.n-1)
                        :LV_CLAMP(0,(y+scroll_y-view.top)/110,view.n-1);
        uint8_t *order=view.grid?grid_order:deck.cards;
        while(i!=to){
            int j=i+(to>i?1:-1),a=view.slot[i],b=view.slot[j];
            uint8_t tmp=order[a];order[a]=order[b];order[b]=tmp;
            view.item[i]=view.item[j];view.item[j]=obj;
            animate_ui(view.item[i],shift_x,item_x(j)-item_x(i),0,155);
            animate_ui(view.item[i],shift_y,item_y(j)-item_y(i),0,155);
            lv_obj_t *t=view.value[i];view.value[i]=view.value[j];view.value[j]=t;
            t=view.sub[i];view.sub[i]=view.sub[j];view.sub[j]=t;
            i=j;
        }
        view.held=i;place(NULL,*offset);
        lv_obj_set_pos(obj,view.grid?pt.x-78:0,y-view.offset);
        break;
    case LV_EVENT_RELEASED:
        if(view.brake && !gesture_navigating())gesture_block();
        if(view.held>=0){
            if(view.grid){
                lv_obj_set_style_bg_color(lv_obj_get_child(obj,0),C(PANEL),0);
                lv_obj_set_style_transform_scale(obj,256,0);
            }
            int dx=lv_obj_get_x(obj)-item_x(i),dy=lv_obj_get_y(obj)-item_y(i);
            view.held=-1;
            if(view.grid)grid_y=(grid_y+GRID_PITCH/2)/GRID_PITCH*GRID_PITCH;
            else scroll_y=(scroll_y+55)/110*110;
            place(NULL,view.grid?grid_y:scroll_y);commit_order();
            animate_ui(obj,shift_x,dx,0,180);animate_ui(obj,shift_y,dy,0,180);
        }
        else if(!view.grid && gesture_cancelled() && !gesture_navigating()){
            int dest=LV_CLAMP(0,scroll_y+LV_CLAMP(-220,view.last_delta*4,220),view.limit);
            animate_ui(view.list,place,scroll_y,((dest+55)/110)*110,200);
        }
        break;
    default:break;
    }
}
void deck_create(void){
    memset(&view,0,sizeof view);view.held=-1;
    view.grid=watch_current()==LAUNCHER;
    view.list=box(root,20,57,370,view.grid?GRID_VIEW:429,0,0);
#ifdef WATCH206_MUSIC
    if(view.grid){
        for(int i=0,j=0;i<GRID_COUNT;i++)
            grid_order[i]=i==flow_position?TRANSFER:(i-(i>flow_position)==music_position?MUSIC:deck.grid[j++]);
    }
#endif
    lv_obj_add_flag(view.list,LV_OBJ_FLAG_EVENT_BUBBLE);
    for(int i=0;i<(view.grid?GRID_COUNT:7);i++)if(view.grid || (deck.mask&(1<<i)))view.slot[view.n++]=i;
    view.top=LV_MAX(0,4-view.n)*55;view.limit=LV_MAX(0,view.n-4)*110;
    if(view.grid){
        view.limit=LV_MAX(0,((view.n+2)/3)*GRID_PITCH-GRID_VIEW);
        grid_y=LV_MIN(grid_y,view.limit);
        if(view.limit){
            box(root,399,198,4,108,2,UI_TRACK);
            view.thumb=box(root,399,198+grid_y*60/view.limit,4,48,2,GRAY);
        }
    }else scroll_y=LV_MIN(scroll_y,view.limit);
    if(!view.n){
        glyph(root,188,164,MANAGE,GRAY);label(root,20,226,370,UI_BODY,WHITE,"卡片已全部隐藏");
        button(95,300,220,62,accent_color(),"管理卡片",MANAGE);
    }
    for(int i=0;i<view.n;i++){
        int id=view.grid?grid_order[i]:deck.cards[view.slot[i]];
        const app *a=&registry[id];
        lv_obj_t *p=ui_surface(view.list,item_x(i),item_y(i),view.grid?116:370,view.grid?GRID_HEIGHT:99,16,view.grid?0:PANEL,id,false);
        lv_obj_set_style_transform_pivot_x(p,view.grid?58:185,0);
        lv_obj_set_style_transform_pivot_y(p,view.grid?64:49,0);
        view.item[i]=p;lv_obj_add_event_cb(p,reorder,LV_EVENT_ALL,NULL);
        if(view.grid){
            box(p,21,6,74,74,18,PANEL);glyph(p,41,26,id,a->color);
            const lv_font_t *font=&card_20;
#ifdef WATCH206_MUSIC
            if(id==MUSIC)font=&music_21;
            if(id==TRANSFER)font=&flow_21;
#endif
            label(p,0,89,116,font,WHITE,a->name);
        }else{
            glyph(p,14,12,id,a->color);left(p,56,16,139,&card_21,a->color,a->name);
            view.sub[i]=ui_line(p,17,59,183,&card_18,GRAY,"",LV_TEXT_ALIGN_LEFT);
            view.value[i]=ui_line(p,202,32,150,UI_TITLE,WHITE,"",LV_TEXT_ALIGN_RIGHT);
        }
    }
    if(!view.grid){
        unsigned mask=MINUTE;
        for(int i=0;i<view.n;i++){
            int id=deck.cards[view.slot[i]];
            if(id==ACTIVITY)mask|=STEPS;
            if(id==TIMER)mask|=COUNTDOWN;
            if(id==CODEX)mask|=TASK;
            if((id==STOPWATCH && chrono_running()) || (id==POMODORO && focus_running()))mask|=SECOND;
        }
        subscribe(mask);
    }
}
