#include "internal.h"
#include "transfer.h"
#ifndef ESP_PLATFORM
// Desktop UI fixture only. No listener or radio.
static wf_state demo;
bool transfer_active(void){return demo.phase==WF_ON;}
static wf_state wf_status(void){return demo;}
static void wf_request_mode(int op){
    demo=op==WF_STOP?(wf_state){0}:(wf_state){.phase=WF_ON,.ap=op==WF_AP,
        .ip="192.168.4.1",.pin="12345678",.password="DEMO12345678"};
}
#endif
static lv_timer_t *poll;
static lv_obj_t *panel,*activity;
static int last;
static void text_at(int y,unsigned color,const char *s){
    label(panel,0,y,W,&flow_21,color,s);
}
static void choice(int y,int op,unsigned color,const char *title,const char *detail){
    lv_obj_t *row=ui_surface(panel,26,y,358,93,24,PANEL,op,false);
    glyph(row,18,28,op==WF_LAN?WIFI:TRANSFER,color);
    left(row,70,13,260,&flow_21,color,title);
    left(row,70,49,276,&flow_21,WHITE,detail);
}
static void paint(wf_state s){
    lv_obj_clean(panel);activity=NULL;
    if(s.phase==WF_ON){
        char url[50],line[80];
        snprintf(url,sizeof url,"http://%s:8080",s.ip);
        text_at(0,SKY,s.ap?"手表热点  Watch206-Flow":"局域网  /  无线传输");
        if(s.ap){
            snprintf(line,sizeof line,"热点密码  %s",s.password);
            text_at(32,WHITE,line);
        }else text_at(32,GRAY,"连接同一网络后扫码");
#if LV_USE_QRCODE
        lv_obj_t *qr=lv_qrcode_create(panel);
        lv_qrcode_set_size(qr,156);lv_qrcode_set_quiet_zone(qr,true);
        lv_qrcode_set_light_color(qr,C(WHITE));lv_qrcode_set_dark_color(qr,C(0));
        lv_qrcode_update(qr,url,strlen(url));lv_obj_set_pos(qr,127,69);
#else
        glyph(panel,188,132,TRANSFER,SKY);
#endif
        text_at(230,WHITE,url);
        snprintf(line,sizeof line,"网页配对码  %.4s  %s",s.pin,s.pin+4);
        text_at(265,TEAL,line);
        activity=label(panel,0,302,W,&flow_21,GRAY,"");
        lv_obj_t *end=ui_surface(panel,65,350,280,61,28,PANEL,WF_STOP,false);
        label(end,0,15,280,&flow_21,0xff967e,"结束传输");
        return;
    }
    glyph(panel,188,15,TRANSFER,SKY);
    text_at(61,WHITE,"无线传输");
    if(s.phase==WF_START||s.phase==WF_END){
        text_at(164,GRAY,s.phase==WF_START?"正在准备网络和存储卡":"正在关闭");
        if(s.phase==WF_START){
            lv_obj_t *end=ui_surface(panel,65,282,280,65,28,PANEL,WF_STOP,false);
            label(end,0,18,280,&flow_21,WHITE,"取消");
        }
        return;
    }
    const char *tip=s.phase==WF_NO_CARD?"请检查 TF 卡后重试":
        s.phase==WF_NEED_WIFI?"请在设置中连接 Wi-Fi":
        s.phase==WF_BUSY?"请先关闭其他网络服务或 Wi-Fi":
        s.phase==WF_ERROR?"启动失败，请重试":
        s.phase==WF_EXPIRED?"空闲超时，已关闭":"电脑或手机浏览器管理 TF 卡";
    text_at(108,s.phase==WF_OFF?GRAY:0xffbd82,tip);
    choice(164,WF_LAN,TEAL,"局域网","使用同一 Wi-Fi");
    choice(272,WF_AP,SKY,"手表热点","连接手表，无需路由器");
    text_at(389,GRAY,"传输时将停止音乐播放");
}
static void refresh(lv_timer_t *unused){
    (void)unused;
    wf_state s=wf_status();
    int phase=s.phase*2+s.ap;
    if(last!=phase){paint(s);last=phase;}
    if(activity){
        char line[64];
        if(s.activity)snprintf(line,sizeof line,"%s   %u%%",s.activity==1?"正在上传":s.activity==2?"正在校验":"正在下载",s.percent);
        else strcpy(line,"空闲 5 分钟自动关闭");
        if(strcmp(lv_label_get_text(activity),line))lv_label_set_text(activity,line);
    }
}
void transfer_create(void){
    panel=box(root,0,55,W,425,0,0);last=-1;
    lv_obj_add_flag(panel,LV_OBJ_FLAG_EVENT_BUBBLE);
    refresh(NULL);poll=lv_timer_create(refresh,300,NULL);
}
void transfer_destroy(void){
    if(poll)lv_timer_delete(poll);
    poll=NULL;panel=NULL;activity=NULL;
}
void transfer_action(int op){wf_request_mode(op);refresh(NULL);}
