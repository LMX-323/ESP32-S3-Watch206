#include "internal.h"

// Stable ids are stored in the preferences. Do not reorder after deployment.
enum { PULSE, ORBIT, QUIET, DUSK, MONO, TERMINAL, FACE_COUNT };
enum { WALK, FOCUS, AGENT, BATTERY, QUOTA, WIDGET_COUNT };
typedef struct { const char *name; unsigned color,background,event; int page; } widget;
static const widget widgets[WIDGET_COUNT]={
    [WALK]={"步数",MINT,0x192318,STEPS,ACTIVITY},
    [FOCUS]={"计时器",CORAL,0x2b1e19,COUNTDOWN,TIMER},
    [AGENT]={"Codex",SKY,0x122433,TASK,CODEX},
    [BATTERY]={"电量",0x76ebcb,0x102925,POWER,ENERGY},
    [QUOTA]={"剩余额度",0xd6b3ff,0x251c32,TASK,CODEX}
};
typedef struct {int x,y,w,h;} slot_rect;
typedef struct {
    const char *name;
    unsigned accent;
    int count;
    void (*build)(void);
    slot_rect slots[3];
} face;
static void pulse(void),orbit(void),quiet(void),dusk(void),mono(void),terminal(void);
static const face faces[FACE_COUNT]={
    [PULSE]={"脉动",MINT,3,pulse,{{20,233,179,118},{211,233,179,118},{20,364,370,80}}},
    [ORBIT]={"星轨",CORAL,2,orbit,{{23,383,176,76},{211,383,176,76}}},
    [QUIET]={"留白",0xc8b5ff,2,quiet,{{255,95,132,111},{255,219,132,111}}},
    [DUSK]={"暮光",0xffb492,2,dusk,{{16,379,185,76},{209,379,185,76}}},
    [MONO]={"Mono",WHITE,2,mono,{{20,405,181,68},{209,405,181,68}}},
    [TERMINAL]={"Terminal",TEAL,2,terminal,{{20,353,179,96},{211,353,179,96}}}
};
typedef struct {
    unsigned selected;
    uint8_t slots[FACE_COUNT][3],style[FACE_COUNT]; // color index + bit 2 for seconds
} preferences;
#define DEFAULT_PREFS {MONO,{{WALK,FOCUS,AGENT},{WALK,FOCUS},{BATTERY,WALK},{WALK,BATTERY},{WALK,FOCUS},{AGENT,QUOTA}},{4,4}}
static preferences prefs=DEFAULT_PREFS;
static unsigned candidate;
static uint8_t draft[3],draft_style;
// The Mono weather slot reuses the original timer preference for compatibility.
static bool weather_slot(unsigned face_id,int index,unsigned widget_id){
    return face_id==MONO && index==1 && widget_id==FOCUS;
}
static const char *draft_name(int i){
    return weather_slot(candidate,i,draft[i])?"本地 °C":widgets[draft[i]].name;
}
static bool simplified,aod;
static unsigned color_for(unsigned f,unsigned style){
    const unsigned palette[]={faces[f].accent,SKY,CORAL,LILAC};
    return palette[style&3];
}
static unsigned face_color(void){return color_for(prefs.selected,prefs.style[prefs.selected]);}
static const char *days[]={"日","一","二","三","四","五","六"};
static lv_obj_t *clocktext,*minutes,*date,*battery,*dial,*seconds,*daymark;
static lv_obj_t *values[3],*bars[3];
static int bar_width[3];
static int last_second;
static lv_obj_t *week[7];
unsigned watch_face(void){return prefs.selected;}
unsigned watch_slot(unsigned index){return index<(unsigned)faces[prefs.selected].count?prefs.slots[prefs.selected][index]:WIDGET_COUNT;}

// V4 payload: selection 3, ordered slot permutations 6+5*5,
// per-face styles 6*3, version 4. CRC-8 over seven little-endian bytes.
static uint8_t checksum(uint64_t word){
    uint8_t crc=0;
    for(int i=0;i<7;i++,word>>=8){
        crc^=(uint8_t)word;
        for(int j=0;j<8;j++)crc=(uint8_t)((crc<<1)^((crc&128)?7:0));
    }
    return crc;
}
uint64_t watch_preferences(void){
    uint64_t word=(UINT64_C(4)<<52)|prefs.selected;
    int bit=3;
    for(int f=0;f<FACE_COUNT;f++){
        unsigned rank=0,seen=0;
        for(int i=0;i<faces[f].count;i++){
            unsigned id=prefs.slots[f][i],digit=0;
            for(unsigned j=0;j<id;j++)if(!(seen&(1u<<j)))digit++;
            rank=rank*(WIDGET_COUNT-i)+digit;
            seen|=1u<<id;
        }
        word|=(uint64_t)rank<<bit;
        bit+=f?5:6;
        word|=(uint64_t)prefs.style[f]<<(34+3*f);
    }
    return word|((uint64_t)checksum(word)<<56);
}
static bool unpack_v4(preferences *p,uint64_t word){
    if(((word>>52)&15)!=4 || checksum(word)!=(word>>56) || (word&7)>=FACE_COUNT)return false;
    p->selected=word&7;
    int bit=3;
    for(int f=0;f<FACE_COUNT;f++){
        int n=faces[f].count;
        unsigned rank=(word>>bit)&(f?31:63),digit[3],seen=0;
        bit+=f?5:6;
        for(int i=n-1;i>=0;i--){
            digit[i]=rank%(WIDGET_COUNT-i);
            rank/=WIDGET_COUNT-i;
        }
        if(rank)return false;
        for(int i=0;i<n;i++){
            unsigned id=0;
            while((seen&(1u<<id)) || digit[i]){
                if(!(seen&(1u<<id)))digit[i]--;
                id++;
            }
            p->slots[f][i]=id;
            seen|=1u<<id;
        }
        p->style[f]=(word>>(34+3*f))&7;
    }
    return true;
}
static bool unpack_legacy(preferences *p,uint32_t word){
    bool v2=(word&0xff800000u)==0xa0000000u && (word&3)<3;
    if(!v2 && (word>>29)!=6)return false;
    p->selected=word&3;
    int bit=2;
    for(int f=0;f<(v2?3:4);f++){
        unsigned seen=0;
        for(int i=0;i<faces[f].count;i++,bit+=3){
            unsigned id=(word>>bit)&7;
            if(id>=WIDGET_COUNT || (seen&(1u<<id)))return false;
            seen|=1u<<id;p->slots[f][i]=id;
        }
    }
    return true;
}
bool watch_select_face(unsigned id){
    if(id>=FACE_COUNT)return false;
    prefs.selected=id;
    if(root && watch_current()==HOME)watch_show(HOME);
    return true;
}
bool watch_restore(uint64_t word){
    preferences p=DEFAULT_PREFS;
    if(!(word<=UINT32_MAX?unpack_legacy(&p,(uint32_t)word):unpack_v4(&p,word)))return false;
    prefs=p;
    return watch_select_face(p.selected);
}
static void format_value(unsigned id,char *buf,size_t n){
    switch(id){
        case WALK:
            if(data.steps>99999)snprintf(buf,n,"%u",data.steps);
            else format_steps(buf,n);
            break;
        case FOCUS:{
            int sec=watch_seconds();
            if(sec>=3600)snprintf(buf,n,"%02dh%02d",sec/3600,sec/60%60);
            else snprintf(buf,n,"%02d:%02d",sec/60,sec%60);
            break;
        }
        case AGENT:snprintf(buf,n,"%s",bridge_status(true));break;
        case BATTERY:
            if(data.battery>100)snprintf(buf,n,"--");
            else snprintf(buf,n,"%u%%",data.battery);
            break;
        case QUOTA:if(data.quota<0||data.quota>100)snprintf(buf,n,"--");else snprintf(buf,n,"%d%%",data.quota);break;
    }
}
static unsigned percent(unsigned id){
    switch(id){
        case WALK:return !data.goal?0:data.steps>=data.goal?100:(unsigned)((uint64_t)data.steps*100/data.goal);
        case FOCUS:return watch_seconds()*100/watch_timer_duration();
        case AGENT:return data.done?100:0;
        case BATTERY:return data.battery<=100?data.battery:0;
        default:return data.quota<0||data.quota>100?0:(unsigned)data.quota;
    }
}
// Align the visible digits to the 68 px row. Descending commas and
// the raised degree mark must not shift the baseline.
static void mono_metric(lv_obj_t *value,const char *text,int width){
    const lv_font_t *font=&metric_28;
    lv_point_t extent;
    lv_text_get_size(&extent,text,font,0,0,LV_COORD_MAX,LV_TEXT_FLAG_NONE);
    if(extent.x>width){
        lv_text_get_size(&extent,text,UI_BODY,0,0,LV_COORD_MAX,LV_TEXT_FLAG_NONE);
        font=extent.x>width?UI_META:UI_BODY;
    }
    lv_font_glyph_dsc_t d;
    lv_font_get_glyph_dsc(font,&d,!strcmp(text,"--")?'-':'0',0);
    int baseline=font->line_height-font->base_line;
    lv_obj_set_style_text_font(value,font,0);
    lv_obj_set_y(value,34-baseline+d.ofs_y+d.box_h/2);
    lv_label_set_text(value,text);
}
static void component(int index,int x,int y,int w,int h){
    unsigned id=watch_slot(index);
    const widget *v=&widgets[id];
    bool wide=w>250, small=h<90, narrow=w<145;
    if(prefs.selected==MONO){
        lv_obj_t *p=ui_surface(root,x,y,w,h,20,0,v->page,false);
        if(id==WALK){
            box(p,31,27,8,13,4,GRAY);box(p,34,42,6,7,3,GRAY);
            box(p,44,19,8,13,4,GRAY);box(p,43,34,6,7,3,GRAY);
            values[index]=left(p,64,0,w-64,&metric_28,0xe6ebf0,"");
            return;
        }
        bool stacked=id==QUOTA || id==AGENT;
        label(p,0,stacked?7:25,stacked?w:70,UI_META,GRAY,v->name);
        values[index]=label(p,stacked?0:70,stacked?33:22,stacked?w:w-70,UI_BODY,WHITE,"");
        return;
    }
    if(prefs.selected==DUSK){
        lv_obj_t *p=box(root,x,y,w,h,24,0x0c1325);tap(p,v->page);
        label(p,0,3,w,&watch_17,face_color(),v->name);
        values[index]=label(p,0,31,w,id==AGENT?&watch_22:&watch_34,WHITE,"");
        return;
    }
    lv_obj_t *b=box(root,x,y,w,h,small?24:28,v->background);
    tap(b,v->page);
    if(wide){
        box(b,19,15,50,50,16,v->color);
        const char *icons[]={"///","T",">_","%","Q"};
        label(b,19,25,50,&watch_22,DARK,icons[id]);
        left(b,84,24,108,&watch_22,WHITE,v->name);
        values[index]=label(b,194,24,125,&watch_22,v->color,"");
        label(b,316,23,34,&watch_22,v->color,">");
    }else{
        int y0=small?7:narrow?13:10;
        label(b,0,y0,w,&watch_17,v->color,v->name);
        const lv_font_t *font=(id==AGENT||narrow)?&watch_22:&watch_34;
        values[index]=label(b,0,small?33:narrow?46:39,w,font,WHITE,"");
        if(!small && id!=AGENT){
            bar_width[index]=w-44;
            box(b,22,h-19,w-44,5,3,0x374044);
            bars[index]=box(b,22,h-19,1,5,3,v->color);
        }
    }
}
static void line(lv_layer_t *l,int x,int y,int u,int v,int width,unsigned color){
    lv_draw_line_dsc_t d;lv_draw_line_dsc_init(&d);
    d.p1.x=x;d.p1.y=y;d.p2.x=u;d.p2.y=v;
    d.width=width;d.color=C(color);d.round_start=1;d.round_end=1;
    lv_draw_line(l,&d);
}
static void radial(lv_layer_t *l,int cx,int cy,int angle,int from,int to,int width,unsigned color){
    int dx=lv_trigo_sin(angle),dy=-lv_trigo_sin(angle+90);
    line(l,cx+dx*from/32768,cy+dy*from/32768,cx+dx*to/32768,cy+dy*to/32768,width,color);
}
static void dial_draw(lv_event_t *e){
    lv_layer_t *l=lv_event_get_layer(e);
    lv_area_t a;lv_obj_get_coords(lv_event_get_target_obj(e),&a);
    int r=lv_area_get_width(&a)/2-6;
    bool mini=r<120;
    int x=a.x1+r+6,y=a.y1+r+6;
    if(!mini){
        for(int i=0;i<60;i++)
            if(i%15!=0)radial(l,x,y,i*6,147,149,i%5?1:3,i%5?0x334455:0xba9968);
    }
    for(int i=0;i<60;i++){
        bool major=i%5==0;
        int len=major?r/11:r/28;
        radial(l,x,y,i*6,r-len,r,major?(mini?3:6):(mini?1:2),
            i==0?(mini?color_for(candidate,draft_style):face_color()):major?0xffdda0:0x627080);
    }
    int hour=mini?10:data.hour,minute=mini?9:data.minute;
    int hr=(hour%12)*30+minute/2;
    radial(l,x,y,hr,-r/10,r*48/100,mini?6:13,0xffce81);
    radial(l,x,y,minute*6,-r/10,r*74/100,mini?4:8,WHITE);
    if(!mini){
        radial(l,x,y,hr,23,76,5,0x574127);
        radial(l,x,y,minute*6,25,123,3,0x3d5065);
    }
    if(!system_saver() && ((mini?draft_style:prefs.style[ORBIT])&4))radial(l,x,y,(mini?37:data.second)*6,-r/6,r*85/100,mini?1:3,CORAL);
    line(l,x,y,x+1,y,mini?7:16,CORAL);
    line(l,x,y,x+1,y,mini?3:6,DARK);
}
static void seconds_draw(lv_event_t *e){
    lv_area_t a;lv_obj_get_coords(lv_event_get_target_obj(e),&a);
    for(int i=0;i<60;i++){
        int x=a.x1+6*i+2,dy=i%5==0?6:3;
        line(lv_event_get_layer(e),x,a.y1+8-dy,x,a.y1+8+dy,3,i<=(watch_needs_seconds()?data.second:data.minute)?face_color():0x293039);
    }
}
static void pulse(void){
    date=left(root,32,47,230,&watch_22,WHITE,"");
    clocktext=label(root,0,86,W,&dial_102,WHITE,"");
    seconds=box(root,26,193,360,18,0,0);
    lv_obj_add_event_cb(seconds,seconds_draw,LV_EVENT_DRAW_MAIN,NULL);
}
static void orbit(void){
    dial=box(root,19,10,372,372,186,0x0b101a);
    box(dial,45,45,282,282,141,0x202b38);
    box(dial,46,46,280,280,140,0x101b28);
    box(dial,81,81,210,210,105,0x253140);
    box(dial,82,82,208,208,104,0x0a141f);
    label(dial,93,105,186,&watch_17,0xf4ce90,"O R B I T");
    label(dial,93,242,186,&watch_17,0x9badbf,"S 3   /   2 0 6");
    lv_obj_add_event_cb(dial,dial_draw,LV_EVENT_DRAW_POST,NULL);
    label(dial,138,30,96,&watch_34,WHITE,"12");
    label(dial,138,298,96,&watch_34,WHITE,"6");
    label(dial,26,165,42,&watch_34,WHITE,"9");
    box(dial,291,168,48,36,10,0x222f42);
    date=label(dial,285,171,60,&watch_22,face_color(),"");
}
static void dusk(void){
    box(root,0,0,W,H,0,0x0c1325);
    landscape(root,0,0,W,380);
    date=label(root,0,46,W,&watch_22,0xffead7,"");
    clocktext=label(root,0,76,W,&dial_102,0xfff2e4,"");
    box(root,204,395,1,46,0,0x344158);
}
static void quiet(void){
    date=left(root,36,48,300,&watch_22,0xe3dafd,"");
    box(root,336,51,21,21,11,face_color());
    box(root,348,45,21,21,11,0);
    clocktext=label(root,6,91,242,&dial_150,0xd3c4ff,"");
    minutes=label(root,6,222,242,&dial_150,WHITE,"");
    daymark=box(root,0,383,43,43,22,face_color());
    for(int i=0;i<7;i++)week[i]=label(root,25+i*53,392,43,&watch_17,GRAY,days[(i+1)%7]);
}
static void invalidate_hand(int sec){
    lv_area_t a;
    lv_obj_get_coords(dial,&a);
    int x=a.x1+186,y=a.y1+186;
    int dx=lv_trigo_sin(sec*6),dy=-lv_trigo_sin(sec*6+90);
    int x1=x-dx*30/32768,x2=x+dx*153/32768;
    int y1=y-dy*30/32768,y2=y+dy*153/32768;
    lv_area_t bounds={LV_MIN(x1,x2)-5,LV_MIN(y1,y2)-5,LV_MAX(x1,x2)+5,LV_MAX(y1,y2)+5};
    lv_obj_invalidate_area(dial,&bounds);
}
#include "mono.inc"
#include "terminal.inc"
static void reduced(unsigned f){
    unsigned col=color_for(f,prefs.style[f]);
    label(root,0,113,W,&watch_22,col,faces[f].name);
    clocktext=label(root,0,182,W,&dial_102,0xb2b9c1,"");
    date=label(root,0,316,W,&watch_22,GRAY,"");
    battery=label(root,0,365,W,&watch_22,col,"");
}
void face_create(void){
    unsigned f=prefs.selected;
    simplified=false;
    unsigned events=MINUTE|POWER;
    lv_obj_t *surface=box(root,0,0,W,H,0,0);
    tap(surface,f==MONO&&!simplified?MONO_BLANK:PICKER);
    lv_obj_set_style_bg_color(surface,C(0),LV_STATE_PRESSED);
    if(simplified)reduced(f);
    else{
        if((prefs.style[f]&4) && !system_saver())events|=SECOND;
        faces[f].build();
        if((events&SECOND) && f!=PULSE && f!=ORBIT){
            seconds=box(root,26,f==QUIET?348:f==DUSK?344:f==MONO?475:324,360,18,0,0);
            lv_obj_add_event_cb(seconds,seconds_draw,LV_EVENT_DRAW_MAIN,NULL);
        }
        for(int i=0;i<faces[f].count;i++){
            slot_rect r=faces[f].slots[i];
            if(weather_slot(f,i,watch_slot(i))){mono_weather();continue;}
            component(i,r.x,r.y,r.w,r.h);
            events|=widgets[watch_slot(i)].event;
        }
    }
    subscribe(events);
    shell_home(f==MONO&&!simplified);
    if(f==MONO&&!simplified){return;}
    lv_obj_t *handle=box(root,102,460,206,42,18,f==DUSK?0x0c1325:0);
    tap(handle,LAUNCHER);
    for(int i=0;i<3;i++)box(handle,90+i*11,15,6,6,3,0x9ca6b3);
}
void face_update(unsigned changed){
    char buf[48];
    int f=prefs.selected;
    if(changed&MINUTE){
        if(!simplified && f==ORBIT)snprintf(buf,sizeof buf,"%02d",data.day);
        else snprintf(buf,sizeof buf,"%d月%d日   周%s",data.month,data.day,days[data.weekday%7]);
        lv_label_set_text(date,buf);
        if(simplified || (f!=ORBIT && f!=QUIET)){
            snprintf(buf,sizeof buf,"%02d:%02d",data.hour,data.minute);
            lv_label_set_text(clocktext,buf);
        }else if(f==QUIET){
            snprintf(buf,sizeof buf,"%02d",data.hour);lv_label_set_text(clocktext,buf);
            snprintf(buf,sizeof buf,"%02d",data.minute);lv_label_set_text(minutes,buf);
            int day=(data.weekday+6)%7;
            lv_obj_set_x(daymark,25+day*53);
            for(int i=0;i<7;i++)
                lv_obj_set_style_text_color(week[i],C(i==day?DARK:GRAY),0);
        }
    }
    if(simplified && (changed&POWER)){
        format_value(BATTERY,buf,sizeof buf);lv_label_set_text(battery,buf);
        
    }
    if(simplified)return;
    if(seconds && (changed&(SECOND|MINUTE))){
        if((changed&MINUTE) || data.second!=last_second+1)lv_obj_invalidate(seconds);
        else{
            lv_area_t tick;lv_obj_get_coords(seconds,&tick);
            tick.x1+=6*data.second;tick.x2=tick.x1+5;
            lv_obj_invalidate_area(seconds,&tick);
        }
        last_second=data.second;
    }
    if(f==ORBIT && (changed&(MINUTE|SECOND))){
        if(changed&MINUTE)lv_obj_invalidate(dial);
        else {invalidate_hand(last_second);invalidate_hand(data.second);}
        last_second=data.second;
    }
    for(int i=0;i<faces[f].count;i++){
        unsigned id=watch_slot(i);
        if(weather_slot(f,i,id))continue;
        if(!(widgets[id].event&changed))continue;
        format_value(id,buf,sizeof buf);
        if(f==MONO && id==WALK)mono_metric(values[i],buf,faces[f].slots[i].w-64);
        else lv_label_set_text(values[i],buf);
        if(bars[i]){
            unsigned p=percent(id);
            lv_obj_set_width(bars[i],bar_width[i]*(p>100?100:p)/100);
        }
    }
}
void face_destroy(void){
    mono_destroy();
    seconds=NULL;
    memset(values,0,sizeof values);memset(bars,0,sizeof bars);
}

static void load_draft(void){
    draft_style=prefs.style[candidate];
    memcpy(draft,prefs.slots[candidate],sizeof draft);
}
void face_begin(void){
    candidate=prefs.selected;
    aod=false;
    load_draft();
}
static void picker_header(const char *title){
    ui_header(title);
}
static void preview(void){
    unsigned accent=color_for(candidate,draft_style);
    lv_obj_t *p=box(root,101,86,208,252,42,0x10141a);
    lv_obj_set_style_border_width(p,2,0);
    lv_obj_set_style_border_color(p,C(0x303640),0);
    if(candidate==MONO)mono_preview(p);
    else if(candidate==TERMINAL)terminal_preview(p);
    else if(candidate==ORBIT){
        lv_obj_t *d=box(p,12,7,180,180,90,0x0e1724);
        lv_obj_add_event_cb(d,dial_draw,LV_EVENT_DRAW_MAIN,NULL);
    }else if(candidate==PULSE){
        label(p,14,18,176,&watch_17,accent,"12 / 24       86%");
        label(p,0,57,204,&dial_48,WHITE,"10:28");
        for(int i=0;i<30;i++)box(p,14+6*i,111,3,9,2,i<19?accent:0x43484a);
    }else if(candidate==DUSK){
        landscape(p,5,16,194,168);
        label(p,0,39,204,&dial_48,WHITE,"10:28");
    }else{
        label(p,18,27,168,&watch_17,0xd3c4ff,"12  /  24");
        label(p,4,62,118,&watch_82,0xd3c4ff,"10");
        label(p,4,131,118,&watch_82,WHITE,"28");
        for(int i=0;i<7;i++)box(p,19+i*26,213,10,10,5,i==3?accent:0x53525a);
    }
    for(int i=0;i<faces[candidate].count;i++){
        const widget *v=&widgets[draft[i]];
        int x=14+i*92,y=candidate==PULSE?134:190,w=84,h=41;
        if(candidate==QUIET){x=120;y=64+i*66;w=73;h=58;}
        if(i==2){x=14;y=184;w=176;}
        lv_obj_t *b=box(p,x,y,w,h,13,v->background);
        label(b,0,(h-watch_17.line_height)/2,w,&watch_17,candidate==DUSK?accent:v->color,draft_name(i));
    }
}
void picker_create(void){
    if(aod){
        reduced(candidate);
        char buf[48];
        snprintf(buf,sizeof buf,"%02d:%02d",data.hour,data.minute);
        lv_label_set_text(clocktext,buf);
        snprintf(buf,sizeof buf,"%d月%d日   周%s",data.month,data.day,days[data.weekday%7]);
        lv_label_set_text(date,buf);
        format_value(BATTERY,buf,sizeof buf);lv_label_set_text(battery,buf);

        return;
    }
    picker_header("选择表盘");
    button(308,47,80,42,CARD,"AOD",FACE_AOD);
    preview();
    button(18,176,62,66,CARD,"<",PREV);
    button(330,176,62,66,CARD,">",NEXT);
    unsigned accent=color_for(candidate,draft_style);
    label(root,90,347,230,&watch_22,WHITE,faces[candidate].name);
    for(unsigned i=0;i<FACE_COUNT;i++)box(root,154+i*18,388,12,5,3,i==candidate?accent:0x40434a);
    button(30,413,167,61,CARD,"编辑组件",EDITOR);
    button(209,413,171,61,accent,candidate==prefs.selected?"使用中":"应用",APPLY);
}
void editor_create(void){
    picker_header("编辑组件");

    const char *where[]={"左侧","右侧","底部"};
    for(int i=0;i<faces[candidate].count;i++){
        const widget *v=&widgets[draft[i]];
        lv_obj_t *b=box(root,25,104+i*76,360,68,24,v->background);
        tap(b,SLOT0+i);
        const char *pos=candidate==QUIET?(i==0?"上方":"下方"):where[i];
        left(b,22,22,78,&watch_17,GRAY,pos);
        left(b,107,18,180,&watch_22,v->color,draft_name(i));
        label(b,292,18,46,&watch_22,v->color,">");
    }
    unsigned accent=color_for(candidate,draft_style);
    button(30,339,167,56,accent,(draft_style&3)?"强调色":"默认色",FACE_COLOR);
    button(209,339,171,56,CARD,(draft_style&4)?"秒  开":"秒  关",FACE_SECONDS);
    button(30,412,167,62,CARD,"取消",CANCEL);
    button(209,412,171,62,accent,"保存",SAVE);
}
void face_action(int action){
    if(action==MONO_BLANK)return;
    if(action==MONO_OPEN){
        if(glance.expanded && glance.pressed_id && !notice_locked())shell_open_summary(glance.pressed_id);
        return;
    }
    if(action==MONO_TIME){
        if(watch_current()==HOME && prefs.selected==MONO && !simplified)mono_toggle();
        return;
    }
    if(action==FACE_AOD){aod=true;push_detail(PICKER);return;}
    else if(action==FACE_COLOR||action==FACE_SECONDS){
        if(action==FACE_COLOR)draft_style=(draft_style&4)|((draft_style+1)&3);
        else draft_style^=4;
        watch_show(EDITOR);return;
    }else if(action==CANCEL)load_draft();
    else if(action==NEXT||action==PREV){
        candidate=(candidate+(action==NEXT?1:FACE_COUNT-1))%FACE_COUNT;
        load_draft();
    }else if(action==SAVE||action==APPLY){
        prefs.selected=candidate;
        if(action==SAVE){
            memcpy(prefs.slots[candidate],draft,sizeof draft);
            prefs.style[candidate]=draft_style;
        }
        watch_show(HOME);return;
    }else if(action>=SLOT0 && action<SLOT0+faces[candidate].count){
        int i=action-SLOT0;
        int id=(draft[i]+1)%WIDGET_COUNT;
        for(int j=0;j<faces[candidate].count;j++)if(draft[j]==id)draft[j]=draft[i];
        draft[i]=(uint8_t)id;
        watch_show(EDITOR);return;
    }else return;
    watch_show(PICKER);
}



bool picker_back(void){if(!aod)return false;aod=false;pop_detail();return true;}
