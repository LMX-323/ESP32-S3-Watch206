// LVGL objects and card state are only accessed under the display lock.
#include "driver/gpio.h"
LV_FONT_DECLARE(wrist_21)
extern bool alert_active(void);
extern bool notice_locked(void);
#define WRIST_LOCK 0x2061
static struct {
    lv_obj_t *root, *edit, *body;
    lv_timer_t *timer;
    uint64_t deadline, opened;
    int choice;
    bool waiting, approval;
    char text[257];
} card;
static esp_timer_handle_t buzz_timer;
static void buzz_off(void *arg){ (void)arg; gpio_set_level(GPIO_NUM_18,0); }
static void wrist_buzz(void){
    if(!buzz_timer){
        esp_timer_create_args_t t={.callback=buzz_off,.name="wrist"};
        if(gpio_set_direction(GPIO_NUM_18,GPIO_MODE_OUTPUT)!=ESP_OK ||
           esp_timer_create(&t,&buzz_timer)!=ESP_OK)return;
    }
    gpio_set_level(GPIO_NUM_18,1);
    if(esp_timer_start_once(buzz_timer,130000)!=ESP_OK)buzz_off(NULL);
}
static void card_close(int result){
    if(!card.root)return;
    card.choice=result;
    lv_timer_delete(card.timer);
    lv_obj_delete(card.root);
    card.root=card.edit=card.body=NULL;
    card.timer=NULL;
    power_unlock(WRIST_LOCK);
    system_input();
}
static void card_tick(lv_timer_t *t){
    (void)t;
    if(mono_ms()>=card.deadline || alert_active() || notice_locked() || watch_asleep())
        card_close(-1);
}
static void card_pick(lv_event_t *ev){
    int i=(int)(intptr_t)lv_event_get_user_data(ev);
    if(!card.root || mono_ms()>=card.deadline || mono_ms()-card.opened<350 ||
       alert_active() || notice_locked())return;
    if(card.approval && i==0){
        if(lv_obj_get_scroll_bottom(card.body)>2)return;
        lv_indev_wait_release(input);
    }
    if(card.edit && i==0){
        const char *s=lv_textarea_get_text(card.edit);
        if(!*s)return;
        snprintf(card.text,sizeof card.text,"%s",s);
    }
    card_close(i);
}
static lv_obj_t *card_block(lv_obj_t *parent,int x,int y,int w,int h,int radius,uint32_t color){
    lv_obj_t *o=lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_pos(o,x,y);lv_obj_set_size(o,w,h);
    lv_obj_set_style_radius(o,radius,0);
    lv_obj_set_style_bg_color(o,lv_color_hex(color),0);
    lv_obj_set_style_bg_opa(o,LV_OPA_COVER,0);
    lv_obj_remove_flag(o,LV_OBJ_FLAG_SCROLLABLE|LV_OBJ_FLAG_GESTURE_BUBBLE);
    return o;
}
static lv_obj_t *card_label(lv_obj_t *parent,const char *s,uint32_t color){
    lv_obj_t *o=lv_label_create(parent);
    lv_obj_set_style_text_font(o,&wrist_21,0);
    lv_obj_set_style_text_color(o,lv_color_hex(color),0);
    lv_label_set_text(o,s);
    return o;
}
static void card_button(int i,const char *s,int x,int y,int w,uint32_t bg,bool hold){
    lv_obj_t *o=card_block(card.root,x,y,w,57,19,bg);
    lv_obj_add_flag(o,LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_color(o,lv_color_hex(0x315572),LV_STATE_PRESSED);
    lv_obj_add_event_cb(o,card_pick,hold?LV_EVENT_LONG_PRESSED:LV_EVENT_CLICKED,(void*)(intptr_t)i);
    lv_obj_t *l=card_label(o,s,0xf5f8ff);
    lv_obj_center(l);
}
static bool card_open(const char *msg,const char **labels,int n,bool edit,bool approval,int seconds,bool quiet){
    if(card.waiting || alert_active() || notice_locked())return false;
    if(card.root)card_close(-1);
    if(!power_lock(WRIST_LOCK,(seconds+1)*1000))return false;
    memset(&card,0,sizeof card);
    card.opened=mono_ms();card.deadline=card.opened+seconds*1000ULL;
    card.choice=-1;card.waiting=n||edit;card.approval=approval;
    card.root=card_block(lv_layer_top(),0,0,410,502,0,0x080f18);
    lv_obj_add_flag(card.root,LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *title=card_label(card.root,approval?"CODEX  /  审批   滑到底后长按允许":
                               edit?"CODEX  /  回复":n?"CODEX  /  选择":"CODEX  /  通知",
                               approval?0xffc767:0x64edcc);
    lv_obj_align(title,LV_ALIGN_TOP_MID,0,28);
    int rows=n>2?2:1;
    int top=470-rows*66;
    card.body=card_block(card.root,22,72,366,edit?105:top-84,16,0x131f2e);
    lv_obj_add_flag(card.body,LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(card.body,LV_DIR_VER);
    lv_obj_set_scrollbar_mode(card.body,LV_SCROLLBAR_MODE_AUTO);
    lv_obj_set_style_pad_all(card.body,12,0);
    lv_obj_t *body=card_label(card.body,msg,0xf4f7ff);
    lv_obj_set_width(body,340);
    lv_label_set_long_mode(body,LV_LABEL_LONG_WRAP);
    if(edit){
        card.edit=lv_textarea_create(card.root);
        lv_obj_set_pos(card.edit,23,184);lv_obj_set_size(card.edit,364,60);
        lv_textarea_set_one_line(card.edit,true);
        lv_textarea_set_max_length(card.edit,64);
        lv_obj_set_style_text_font(card.edit,&wrist_21,0);
        lv_obj_t *kb=lv_keyboard_create(card.root);
        lv_obj_set_size(kb,406,217);lv_obj_align(kb,LV_ALIGN_BOTTOM_MID,0,-30);
        lv_keyboard_set_textarea(kb,card.edit);
        lv_obj_add_event_cb(kb,card_pick,LV_EVENT_READY,NULL);
        lv_obj_add_event_cb(kb,card_pick,LV_EVENT_CANCEL,(void*)(intptr_t)-1);
    }else if(!n)card_button(-1,"关闭",45,top,320,0x175455,false);
    else for(int i=0;i<n;i++){
        bool wide=i==n-1 && n%2;
        card_button(i,labels[i],wide?34:24+(i%2)*185,top+(i/2)*66,wide?342:177,
                    i==0?0x126558:approval&&i==1?0x833b46:0x253855,approval&&i==0);
    }
    card.timer=lv_timer_create(card_tick,150,NULL);
    if(!quiet)wrist_buzz();
    return true;
}
