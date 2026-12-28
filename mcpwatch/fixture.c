// Windows test only. The generated includes are slices of the actual firmware.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdatomic.h>
#include <assert.h>
#include <time.h>
#include "lvgl.h"
#include "cJSON.h"
#include "mcpw_sign.h"
static uint64_t now;
static bool locked;
static lv_indev_t *input;
static uint64_t mono_ms(void){return now;}
static bool alert_active(void){return false;}
static bool notice_locked(void){return locked;}
static bool watch_asleep(void){return false;}
#define power_lock(a,b) true
#define power_unlock(a)
#define system_input()
#define lvgl_port_lock(x) 1
#define lvgl_port_unlock()
#define wrist_buzz()
#include "card_test.inc"
static int answer;
static void respond(void){
    assert(card.root);
    now+=500;
    lv_obj_update_layout(card.root);
    if(answer<0){now=card.deadline;card_tick(NULL);return;}
    if(card.edit){
        lv_textarea_set_text(card.edit,"ready");
        lv_obj_send_event(lv_obj_get_child(card.root,3),LV_EVENT_READY,NULL);
    }else{
        lv_obj_t *button=lv_obj_get_child(card.root,2+answer);
        assert(button);
        if(card.approval && answer==0){
            lv_obj_send_event(button,LV_EVENT_CLICKED,NULL);
            assert(card.root);
            if(lv_obj_get_scroll_bottom(card.body)>2){
                lv_obj_send_event(button,LV_EVENT_LONG_PRESSED,NULL);
                assert(card.root);
                lv_obj_scroll_to_y(card.body,3000,LV_ANIM_OFF);
                lv_obj_update_layout(card.root);
            }
            lv_obj_send_event(button,LV_EVENT_LONG_PRESSED,NULL);
        }else lv_obj_send_event(button,LV_EVENT_CLICKED,NULL);
    }
    assert(!card.root);
}
#define vTaskDelay(x) respond()
typedef int esp_err_t;
#define ESP_FAIL -1
#define ESP_OK 0
typedef struct {
    const char *uri,*auth,*body;
    size_t content_len;
} httpd_req_t;
static char sig_buf[65],buf[8193];
#define httpd_req_get_hdr_value_str(r,k,v,n) (snprintf(v,n,"%s",r->auth),0)
#define httpd_req_recv(r,d,n) (memcpy(d,r->body,n),(int)n)
#define httpd_resp_send_err(r,code,msg)
#define httpd_resp_set_type(r,t)
#define httpd_resp_set_hdr(r,k,v) do {if(strcmp(k,"X-MCPWatch-Sig")==0)strcpy(sig_buf,v);}while(0)
#define httpd_resp_sendstr(r,p) (strcpy(buf,p),0)
#include "request_test.inc"
#include "touch_test.inc"
__declspec(dllexport) int hold_events(void){
    const char *labels[]={"Keyboard","Cancel","",""};
    if(!card_open("Reply",labels,4,false,false,45,true))return 0;
    voice_buttons();
    lv_obj_t *hold=lv_obj_get_child(card.root,4);
    if(!hold || voice_check(-1)!=0)return 0;
    lv_obj_send_event(hold,LV_EVENT_PRESSED,NULL);
    if(voice_check(-1)!=0)return 0;
    now+=500;
    lv_obj_send_event(hold,LV_EVENT_PRESSED,NULL);
    if(voice_check(0)!=1)return 0;
    lv_obj_send_event(hold,LV_EVENT_RELEASED,NULL);
    if(voice_check(-1)!=2)return 0;
    card_close(-1);card.waiting=false;
    return 1;
}
__declspec(dllexport) void start(void){
    lv_init();
    lv_display_create(410,502);
    input=lv_indev_create();
    atomic_store(&wrist_active,true);
    wrist_offset=time(NULL);
    wrist_expiry=28800000;
    memset(wrist_key,'a',64);
}
__declspec(dllexport) const char *sign_value(void){return sig_buf;}
__declspec(dllexport) const char *serve(const char *path,const char *auth,const char *body,int choice){
    answer=choice;locked=choice==-2;
    wrist_offset=time(NULL)-now/1000;
    httpd_req_t r={path,auth,body,strlen(body)};
    return wrist_request(&r)==0?buf:NULL;
}
