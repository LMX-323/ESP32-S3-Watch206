#include "internal.h"
#include "music_view.h"
#include <strings.h>
#include <stdlib.h>
#include "cover.h"
#include "src/misc/cache/instance/lv_image_cache.h"
#include "src/draw/lv_draw_triangle.h"
enum { ROW_H=62, LIST_H=372, TRACK_W=336, STORE_MODE=23 };
enum { TOOLS_Y=53, SHADE_Y=145, INFO_Y=199, SEEK_Y=304, KEYS_Y=375, MINI_Y=389, FEATHER=32 };
static lv_obj_t *controls,*empty,*rescan,*knob,*slider,*list,*extent,*thumb;
static lv_obj_t *toolbar,*metadata,*scrubber,*transport_keys;
static int tray_position;
static int preview=-1;
static music_info touch_track;
static bool detail, switching, failed,immersed;
static uint8_t chosen_mode;
bool music_fullscreen(void){return detail;}
static unsigned first;
static lv_timer_t *timer;
static music_info last;
static lv_obj_t *rows[MUSIC_ROWS],*names[MUSIC_ROWS],*notes[MUSIC_ROWS],*formats[MUSIC_ROWS];
static lv_obj_t *status,*title,*meta,*progress,*elapsed,*total,*toggle,*mode;
static const char *state_name(music_state s){
    switch(s){
    case MUSIC_SCAN:case MUSIC_IDLE:return "正在扫描 TF 卡";
    case MUSIC_EMPTY:return "未找到 MP3 或 WAV";
    case MUSIC_NO_CARD:return "未检测到可用的 TF 卡";
    case MUSIC_REMOVED:return "TF 卡已移除或读取失败";
    case MUSIC_INVALID:return "文件损坏或格式不支持";
    case MUSIC_OUTPUT:return "音频设备忙或无法播放";
    case MUSIC_NO_MEMORY:return "资源不足，请重试";
    case MUSIC_PLAYING:return "正在播放";
    case MUSIC_PAUSED:return "已暂停";
    case MUSIC_END:return "播放结束";
    case MUSIC_OPENING:return "正在打开";
    default:return "本地音乐";
    }
}
static lv_obj_t *line(lv_obj_t *parent,int x,int y,int w,unsigned color,const char *text){
    return ui_line(parent,x,y,w,&music_21,color,text,LV_TEXT_ALIGN_CENTER);
}
static lv_obj_t *key(lv_obj_t *parent,int x,int y,int w,int h,const char *text,int action,bool main){
    lv_obj_t *b=ui_surface(parent,x,y,w,h,h/2,main?TEAL:PANEL,action,main);
    return line(b,0,(h-26)/2,w,main?DARK:WHITE,text);
}
static void format_time(lv_obj_t *label_obj,unsigned sec,bool approx){
    char text[20];
    snprintf(text,sizeof text,"%s%02u:%02u",approx?"~":"",sec/60,sec%60);
    perf_label(label_obj,text);
}
static void track_name(unsigned index,lv_obj_t *target,lv_obj_t *format){
    char path[MUSIC_PATH];
    if(!music_path(last.generation,index,path)){lv_label_set_text(target,"");return;}
    char *base=strrchr(path,'/')+1,*ext=strrchr(base,'.');
    if(!ext)return;
    const char *type=!strcasecmp(ext,".mp3")?"MP3":"WAV";
    if(format)lv_label_set_text(format,type);
    else lv_label_set_text_fmt(meta,"%s   ·   本地音乐",type);
    *ext=0;
    // Preserve the original path for I/O. Replace only unrenderable glyphs on screen.
    unsigned char *p=(unsigned char*)base,*dst=p;
    while(*p){
        unsigned char *start=p;
        unsigned c=*p++,n=c<128?0:c<192?4:c<224?1:c<240?2:3;
        if(n==4){*dst++='?';continue;}
        if(n)c&=(1u<<(6-n))-1;
        while(n && (*p&192)==128){c=c*64+(*p++&63);n--;}
        lv_font_glyph_dsc_t g;
        if(n || c<32 || !lv_font_get_glyph_dsc(&music_21,&g,c,0))*dst++='?';
        else while(start<p)*dst++=*start++;
    }
    *dst=0;
    lv_label_set_text(target,base);
}
static void triangle(lv_layer_t *layer,int x,int y,int width,int height,unsigned color){
    lv_draw_triangle_dsc_t d;lv_draw_triangle_dsc_init(&d);
    d.color=C(color);d.opa=layer->opa;
    d.p[0]=(lv_point_precise_t){x,y-height};
    d.p[1]=(lv_point_precise_t){x+width,y};
    d.p[2]=(lv_point_precise_t){x,y+height};
    lv_draw_triangle(layer,&d);
}
static void transport_glyph(lv_event_t *e){
    lv_obj_t *o=lv_event_get_target_obj(e);
    lv_area_t a;lv_obj_get_coords(o,&a);
    int x=(a.x1+a.x2+1)/2,y=(a.y1+a.y2+1)/2;
    int action=(int)(intptr_t)lv_event_get_user_data(e);
    lv_layer_t *layer=lv_event_get_layer(e);
    lv_draw_line_dsc_t d;lv_draw_line_dsc_init(&d);
    d.round_start=d.round_end=true;d.color=C(WHITE);d.width=5;d.opa=layer->opa;
    if(action==MUSIC_PLAY_BUTTON){
        if(last.state==MUSIC_PLAYING){
            d.color=C(WHITE);d.width=9;
            for(int i=-8;i<=8;i+=16){
                d.p1=(lv_point_precise_t){x+i,y-12};d.p2=(lv_point_precise_t){x+i,y+12};
                lv_draw_line(layer,&d);
            }
        }else triangle(layer,x-10,y,28,18,WHITE);
    }else{
        int dir=action==MUSIC_PREVIOUS?-1:1;
        triangle(layer,x-12*dir,y,20*dir,13,WHITE);
        d.p1=(lv_point_precise_t){x+11*dir,y-10};d.p2=(lv_point_precise_t){x+11*dir,y+10};
        lv_draw_line(layer,&d);
    }
}
static void stop_held(lv_event_t *e){
    (void)e;
    if(!gesture_cancelled()){gesture_block();request(MUSIC_HALT);}
}
static void glass(lv_obj_t *b,bool focus){
    lv_obj_set_style_bg_color(b,C(focus?0x296b62:0x090f19),0);
    lv_obj_set_style_bg_opa(b,focus?184:142,0);
    lv_obj_set_style_border_width(b,1,0);
    lv_obj_set_style_border_color(b,C(WHITE),0);
    lv_obj_set_style_border_opa(b,focus?135:65,0);
    lv_obj_set_style_bg_color(b,C(0x397a77),LV_STATE_PRESSED);
}
static lv_obj_t *transport(int x,int y,int size,int action){
    bool main=action==MUSIC_PLAY_BUTTON;
    lv_obj_t *b=ui_surface(transport_keys,x,y,size,size,size/2,main?TEAL:PANEL,action,main);
    glass(b,main);
    if(main)lv_obj_add_event_cb(b,stop_held,LV_EVENT_LONG_PRESSED,NULL);
    lv_obj_add_event_cb(b,transport_glyph,LV_EVENT_DRAW_MAIN,(void*)(intptr_t)action);
    return b;
}
static lv_obj_t *disc_panel(lv_obj_t *parent,int x,int y){
    lv_obj_t *o=box(parent,x,y,88,88,44,0x183533);
    for(int inset=5;inset<=20;inset+=5){
        int size=88-2*inset;
        lv_obj_t *groove=box(o,inset,inset,size,size,size/2,0);
        lv_obj_set_style_bg_opa(groove,LV_OPA_TRANSP,0);
        lv_obj_set_style_border_color(groove,C(0x32615a),0);
        lv_obj_set_style_border_width(groove,1,0);
    }
    box(o,26,26,36,36,18,TEAL);
    box(o,39,39,10,10,5,DARK);
    return o;
}
#include "browser.inc"
static lv_obj_t *photo_layer,*fine,*mini,*mini_title,*message,*badge;
static unsigned requested_serial;
static uint32_t toast_tick;
static bool toasting;
typedef struct {lv_image_dsc_t desc;music_cover *data;} picture;
static void drop_picture(lv_event_t *e){
    picture *pic=lv_event_get_user_data(e);
    lv_image_cache_drop(&pic->desc);
    cover_free(pic->data);free(pic);
}
static void receive_picture(void){
    music_cover *art=music_take_cover(last);
    if(!art)return;
    if(*art->title){
        lv_label_set_text(title,art->title);lv_label_set_text(mini_title,art->title);
    }
    if(*art->artist)lv_label_set_text(meta,art->artist);
    if(!art->pixels){cover_free(art);return;}
    picture *pic=calloc(1,sizeof(*pic));
    if(!pic){cover_free(art);return;}
    pic->data=art;
    pic->desc=(lv_image_dsc_t){.header={.magic=LV_IMAGE_HEADER_MAGIC,.cf=LV_COLOR_FORMAT_RGB565,
        .w=W,.h=H,.stride=W*2},.data_size=W*H*2,.data=(const uint8_t*)art->pixels};
    lv_obj_t *image=lv_image_create(photo_layer);
    lv_obj_remove_flag(image,LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(image,drop_picture,LV_EVENT_DELETE,pic);
    lv_image_set_src(image,&pic->desc);
}
static void mask_gradient(lv_obj_t *p,int y,int height,int from,int to){
    lv_obj_t *shade=box(p,0,y,W,height,0,0);
    lv_obj_set_style_bg_grad_dir(shade,LV_GRAD_DIR_VER,0);
    lv_obj_set_style_bg_grad_color(shade,C(0),0);
    lv_obj_set_style_bg_main_opa(shade,from,0);
    lv_obj_set_style_bg_grad_opa(shade,to,0);
}
// Keep the cover and the two gradients in place. Move just the feathered
// edge of the shade. In particular, do not re-blend a whole photo on
// every frame just to fade out a line of text or a transport button.
static int shade_edge(int p){
    return (H-SHADE_Y+FEATHER)*LV_CLAMP(0,p-60,790)/790;
}
static void clip_shade(lv_event_t *e){
    if(!tray_position)return;
    if(lv_event_get_code(e)==LV_EVENT_COVER_CHECK){
        lv_event_set_cover_res(e,LV_COVER_RES_MASKED);
        return;
    }
    lv_layer_t *layer=lv_event_get_layer(e);
    lv_area_t a;lv_obj_get_coords(lv_event_get_target_obj(e),&a);
    int edge=shade_edge(tray_position);
    a.y2=a.y1+edge-1;a.y1=a.y2-FEATHER+1;
    if(a.y1<=layer->_clip_area.y2 && a.y2>=layer->_clip_area.y1){
        lv_draw_rect_dsc_t d;lv_draw_rect_dsc_init(&d);
        d.bg_grad.dir=LV_GRAD_DIR_VER;
        d.bg_grad.stops[0].color=d.bg_grad.stops[1].color=C(0);
        d.bg_grad.stops[1].opa=edge<169?145*edge/169:145+68*(edge-169)/188;
        lv_draw_rect(layer,&d,&a);
    }
    layer->_clip_area.y1=LV_MAX(layer->_clip_area.y1,a.y2+1);
}
static void tray_part(lv_obj_t *o,int amount,int dy){
    int alpha=LV_CLAMP(0,amount,255);
    lv_obj_set_flag(o,LV_OBJ_FLAG_HIDDEN,!alpha);
    perf_num(o,LV_STYLE_TRANSLATE_Y,(255-alpha)*dy/255);
    perf_num(o,LV_STYLE_OPA,alpha);
}
static void move_tray(void *obj,int32_t p){
    int old=shade_edge(tray_position),edge=shade_edge(p);
    tray_position=p;
    if(old!=edge){
        lv_area_t a;lv_obj_get_coords(obj,&a);
        a.y2=a.y1+LV_MAX(old,edge)-1;
        a.y1+=LV_MIN(old,edge)-FEATHER;
        lv_obj_invalidate_area(obj,&a);
    }
    tray_part(toolbar,last.count?255-p:0,-12);
    tray_part(metadata,425-p,13);
    tray_part(scrubber,last.count?586-p:0,11);
    tray_part(transport_keys,last.count?774-p:0,20);
    tray_part(mini,(p-740)*255/260,19);
}
static void set_immersed(bool hide,bool animate){
    immersed=hide;
    int target=hide?1000:0;
    if(animate)animate_ui(controls,move_tray,tray_position,target,hide?288:304);
    else{
        lv_anim_delete(controls,move_tray);
        move_tray(controls,target);
    }
}
static void show_position(unsigned pos,unsigned seconds){
    int x=(pos*TRACK_W+500)/1000;
    perf_num(progress,LV_STYLE_WIDTH,x);
    perf_num(fine,LV_STYLE_WIDTH,(pos*330+500)/1000);
    perf_num(knob,LV_STYLE_X,x+6);
    format_time(elapsed,seconds,false);
}
// Preview while dragging. Only commit on release for the same playback instance.
static void seek_touch(lv_event_t *e){
    static lv_point_t start;
    static bool active;
    lv_event_code_t code=lv_event_get_code(e);
    if(code!=LV_EVENT_PRESSED && code!=LV_EVENT_PRESSING &&
       code!=LV_EVENT_RELEASED && code!=LV_EVENT_PRESS_LOST)return;
    lv_indev_t *in=lv_indev_active();
    if(!in)return;
    lv_point_t pt;lv_indev_get_point(in,&pt);
    if(code==LV_EVENT_PRESSED){
        start=pt;preview=-1;touch_track=last;
        active=last.duration && (last.state==MUSIC_PLAYING || last.state==MUSIC_PAUSED);
        return;
    }
    if(!active)return;
    if(code==LV_EVENT_PRESS_LOST || alert_active() || last.serial!=touch_track.serial ||
       last.generation!=touch_track.generation || (last.state!=MUSIC_PLAYING && last.state!=MUSIC_PAUSED)){
        active=false;preview=-1;show_position(last.position,last.seconds);return;
    }
    if(preview<0){
        int dx=LV_ABS(pt.x-start.x),dy=LV_ABS(pt.y-start.y);
        if((dy>=dx && dy>=8) || gesture_cancelled() || gesture_navigating()){active=false;return;}
        if(dx<8 && code!=LV_EVENT_RELEASED)return;
        gesture_block();
    }
    lv_area_t a;lv_obj_get_coords(slider,&a);
    int x=LV_CLAMP(0,pt.x-a.x1-16,TRACK_W);
    preview=(x*1000+TRACK_W/2)/TRACK_W;
    show_position(preview,(uint64_t)touch_track.duration*preview/1000);
    if(code==LV_EVENT_RELEASED){
        if(!music_seek(touch_track,preview))show_position(last.position,last.seconds);
        active=false;preview=-1;
    }
}
static void corner_draw(lv_event_t *e){
    lv_obj_t *o=lv_event_get_target_obj(e);
    lv_area_t a;lv_obj_get_coords(o,&a);
    int x=a.x1+28,y=a.y1+28;
    lv_layer_t *layer=lv_event_get_layer(e);
    lv_draw_line_dsc_t d;lv_draw_line_dsc_init(&d);
    d.round_start=d.round_end=true;d.color=C(WHITE);d.width=3;d.opa=layer->opa;
#define SEG(i,j,u,v) do{d.p1=(lv_point_precise_t){x+(i),y+(j)};d.p2=(lv_point_precise_t){x+(u),y+(v)};lv_draw_line(layer,&d);}while(0)
    if(o!=mode){
        for(int i=-8;i<=8;i+=8){SEG(-6,i,11,i);SEG(-12,i,-12,i+1);}
    }else if(!last.repeat){
        SEG(-11,-8,10,-8);SEG(-11,0,1,0);SEG(-11,8,1,8);
        triangle(layer,x+6,y+4,9,6,WHITE);
    }else{
        SEG(-12,2,-12,-5);SEG(-12,-5,-9,-8);SEG(-9,-8,9,-8);
        triangle(layer,x+6,y-8,8,5,WHITE);
        SEG(12,-2,12,5);SEG(12,5,9,8);SEG(9,8,-9,8);
        triangle(layer,x-6,y+8,-8,5,WHITE);
        if(last.repeat==2){d.width=2;SEG(-2,-2,0,-4);SEG(0,-4,0,4);}
    }
#undef SEG
}
static lv_obj_t *corner(int x,int action){
    lv_obj_t *o=ui_surface(toolbar,x,0,56,56,28,0,action,false);
    glass(o,false);lv_obj_add_event_cb(o,corner_draw,LV_EVENT_DRAW_MAIN,NULL);
    return o;
}
static lv_obj_t *overlay(int y,int height){
    lv_obj_t *o=box(root,0,y,W,height,0,0);
    lv_obj_set_style_bg_opa(o,0,0);lv_obj_add_flag(o,LV_OBJ_FLAG_EVENT_BUBBLE);
    return o;
}
static void player(void){
    lv_obj_t *back=box(root,0,0,W,H,0,0x275650);
    lv_obj_set_style_bg_grad_dir(back,LV_GRAD_DIR_VER,0);
    lv_obj_set_style_bg_grad_color(back,C(0x111226),0);
    tap(back,MUSIC_IMMERSE);
    for(int i=0;i<7;i++){
        int r=82-i*7;
        lv_obj_t *g=box(back,205-r,157-r,r*2,r*2,r,i?0x15282e:0x111d24);
        lv_obj_set_style_border_width(g,1,0);
        lv_obj_set_style_border_color(g,C(0x325456),0);
    }
    box(back,178,130,54,54,27,0x73dbca);box(back,199,151,12,12,6,0x17282a);
    photo_layer=overlay(0,H);mask_gradient(root,0,134,175,0);
    controls=overlay(SHADE_Y,H-SHADE_Y);
    mask_gradient(controls,0,169,0,145);
    mask_gradient(controls,169,188,145,213);
    lv_obj_add_event_cb(controls,clip_shade,LV_EVENT_COVER_CHECK,NULL);
    lv_obj_add_event_cb(controls,clip_shade,LV_EVENT_DRAW_MAIN_BEGIN,NULL);
    metadata=overlay(INFO_Y,113);
    scrubber=overlay(SEEK_Y,68);
    transport_keys=overlay(KEYS_Y,96);
    mini=overlay(MINI_Y,H-MINI_Y);mask_gradient(mini,0,113,0,183);
    mini_title=line(mini,32,430-MINI_Y,346,WHITE,"");
    lv_obj_t *base=box(mini,40,478-MINI_Y,330,3,1,0x666b75);
    fine=box(base,0,0,0,3,1,TEAL);
    toolbar=overlay(TOOLS_Y,56);
    mode=corner(25,MUSIC_MODE);corner(329,MUSIC_LIST);
    title=line(metadata,23,250-INFO_Y,364,WHITE,"");
    lv_obj_set_style_text_letter_space(title,1,0);
    meta=line(metadata,25,281-INFO_Y,360,0xd6e2e3,"");
    slider=box(scrubber,21,0,TRACK_W+32,51,0,0);
    lv_obj_set_style_bg_opa(slider,0,0);
    lv_obj_add_flag(slider,LV_OBJ_FLAG_CLICKABLE|LV_OBJ_FLAG_PRESS_LOCK|LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_add_event_cb(slider,seek_touch,LV_EVENT_ALL,NULL);
    lv_obj_t *track=box(slider,16,24,TRACK_W,6,3,WHITE);
    lv_obj_set_style_bg_opa(track,82,0);
    progress=box(slider,16,24,0,6,3,TEAL);
    knob=box(slider,6,17,20,20,10,WHITE);
    elapsed=ui_line(scrubber,37,348-SEEK_Y,156,&watch_17,WHITE,"",LV_TEXT_ALIGN_LEFT);
    total=ui_line(scrubber,216,348-SEEK_Y,157,&watch_17,WHITE,"",LV_TEXT_ALIGN_RIGHT);
    transport(46,386-KEYS_Y,72,MUSIC_PREVIOUS);
    toggle=transport(158,375-KEYS_Y,94,MUSIC_PLAY_BUTTON);
    transport(292,386-KEYS_Y,72,MUSIC_FOLLOWING);
    badge=box(toolbar,112,60-TOOLS_Y,186,44,22,0x071216);
    lv_obj_set_style_bg_opa(badge,175,0);
    message=line(badge,0,9,186,WHITE,"");
    status=line(metadata,20,210-INFO_Y,370,WHITE,"");
    rescan=lv_obj_get_parent(key(root,135,308,140,64,"重扫",MUSIC_PLAY_BUTTON,true));
    lv_obj_add_flag(rescan,LV_OBJ_FLAG_HIDDEN);
    requested_serial=0;toasting=false;
    set_immersed(immersed,false);
}
static void player_sync(music_info before,bool force){
    music_info s=last;
    bool changed=force || before.index!=s.index || before.generation!=s.generation || before.serial!=s.serial;
    if(changed){
        lv_obj_clean(photo_layer);requested_serial=0;
        if(s.count){
            track_name(s.index,title,NULL);
            lv_label_set_text(mini_title,lv_label_get_text(title));
        }
    }
    if(changed || before.state!=s.state || before.seeking!=s.seeking){
        bool bad=s.state>=MUSIC_NO_CARD;
        if((bad || !s.count) && (immersed || tray_position))set_immersed(false,false);
        lv_label_set_text(status,s.seeking?"正在定位":bad || s.state==MUSIC_END || s.state==MUSIC_OPENING?state_name(s.state):"");
        lv_obj_set_style_text_color(status,C(bad?CORAL:WHITE),0);
        lv_obj_set_y(status,(bad?216:202)-INFO_Y);
        if(force || !!before.count!=!!s.count)move_tray(controls,tray_position);
        if(!s.count){lv_label_set_text(title,"请重新插入 TF 卡");lv_label_set_text(meta,"");}
        lv_obj_set_flag(rescan,LV_OBJ_FLAG_HIDDEN,s.count!=0);
        lv_obj_invalidate(toggle);
    }
    if(s.count && s.serial!=requested_serial && s.state!=MUSIC_OPENING &&
       music_send(MUSIC_ART,s.serial))requested_serial=s.serial;
    receive_picture();
    if(force || before.repeat!=s.repeat){
        lv_obj_invalidate(mode);
        if(!force){
            const char *labels[]={"列表播放","列表循环","单曲循环"};
            lv_label_set_text(message,labels[s.repeat]);toasting=true;toast_tick=lv_tick_get();

        }
    }
    if(toasting && lv_tick_elaps(toast_tick)>1150)toasting=false;
    lv_obj_set_flag(badge,LV_OBJ_FLAG_HIDDEN,!toasting || !s.count);
    if(force || before.duration!=s.duration || before.estimate!=s.estimate)
        format_time(total,s.duration,s.estimate);
    if(preview<0 && (changed || before.seconds!=s.seconds || before.position!=s.position ||
       before.seeking!=s.seeking))show_position(s.position,s.seconds);
}
static void refresh(bool force){
    music_info before=last;
    last=music_snapshot();
    if(failed){last.state=MUSIC_NO_MEMORY;last.count=0;}
    if(detail)player_sync(before,force);
    else browser_sync(before,force);
}
static void poll(lv_timer_t *t){(void)t;refresh(false);}
void music_create(void){
    preview=-1;
    if(!switching){
        uint8_t v=0;
        if(svc_read(STORE_MODE,&v,1)!=1 || v>2)v=0;
        chosen_mode=v;failed=!music_send(MUSIC_ENTER,v);
        music_info s=music_snapshot();
        detail=s.state==MUSIC_PLAYING || s.state==MUSIC_PAUSED || s.state==MUSIC_OPENING;
        reset_browser(s);
    }
    if(detail)player();
    refresh(true);
    timer=lv_timer_create(poll,120,NULL);
}
void music_destroy(void){
    if(timer)lv_timer_delete(timer);
    timer=NULL;
    browser_dispose();
    if(!switching)music_send(MUSIC_LEAVE,0);
}
bool music_back(void){
    if(!detail)return browser_back();
    detail=false;switching=true;pop_detail();switching=false;
    return true;
}
void music_action(int action){
    if(action==MUSIC_RESCAN || (detail && action==MUSIC_PLAY_BUTTON && !last.count)){
        failed=!music_send(failed?MUSIC_ENTER: MUSIC_REFRESH,failed?last.repeat:0);
        reset_browser(last);
        if(detail)music_back();
    }else if(!detail){
        if(browser_action(action)){
            detail=true;switching=true;push_detail(MUSIC);switching=false;
        }
    }else if(action==MUSIC_LIST){
        show_queue();music_back();return;
    }else if(action==MUSIC_MODE){
        uint8_t value=(chosen_mode+1)%3;
        if(music_send(MUSIC_REPEAT,value)){
            chosen_mode=value;svc_write(STORE_MODE,&value,1);
        }
    }else if(action==MUSIC_IMMERSE){
        if(last.count && last.state<MUSIC_NO_CARD)set_immersed(!immersed,true);
    }else{
        static const music_op ops[]={MUSIC_TOGGLE,MUSIC_PREV,MUSIC_NEXT,MUSIC_STOP};
        if(action>=MUSIC_PLAY_BUTTON && action<=MUSIC_HALT)music_send(ops[action-MUSIC_PLAY_BUTTON],0);
    }
    refresh(false);
}
