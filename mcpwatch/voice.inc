// Only an LVGL hold on a question card may start a short recording.
#include "upstream/audio_hw.h"
#ifdef WATCH206_MUSIC
#include "music.h"
#endif
#include "mbedtls/gcm.h"
#include "mbedtls/base64.h"
#include "mbedtls/platform_util.h"
#define VOICE_BYTES (16000*2*10)
static int voice_state; // display lock: 0 idle, 1 pressed, 2 released, 3 discard
static lv_obj_t *voice_label;
static void voice_touch(lv_event_t *e){
    lv_event_code_t event=lv_event_get_code(e);
    if(event==LV_EVENT_PRESSED && !voice_state && mono_ms()-card.opened>=350){
#ifdef WATCH206_MUSIC
        music_send(MUSIC_INTERRUPT,0);
#endif
        voice_state=1;
        lv_label_set_text(voice_label,"正在准备...");
    }else if(voice_state==1 && (event==LV_EVENT_RELEASED || event==LV_EVENT_PRESS_LOST)){
        voice_state=event==LV_EVENT_RELEASED?2:3;
        lv_label_set_text(voice_label,voice_state==2?"正在识别...":"已取消");
    }
}
static void voice_buttons(void){
    voice_state=0;
    lv_obj_delete(lv_obj_get_child(card.root,4));
    lv_obj_delete(lv_obj_get_child(card.root,4));
    lv_obj_t *hold=card_block(card.root,30,404,350,60,20,0x11634f);
    lv_obj_add_flag(hold,LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_color(hold,lv_color_hex(0x973144),LV_STATE_PRESSED);
    voice_label=card_label(hold,"按住说话  /  最长 10 秒",0xffffff);
    lv_obj_center(voice_label);
    lv_obj_add_event_cb(hold,voice_touch,LV_EVENT_ALL,NULL);
}
static int voice_check(int sec){
    if(!lvgl_port_lock(120))return -1;
    int state=!card.root || mono_ms()>=card.deadline || !atomic_load(&wrist_active) ||
              alert_active() || notice_locked() || watch_asleep() ? -1 : voice_state;
    if(state==1 && sec>=0)
        lv_label_set_text_fmt(voice_label,"录音中 %d / 10 秒   松开识别",sec);
    lvgl_port_unlock();
    return state;
}
static size_t voice_capture(uint8_t *dest){
    if(voice_check(-1)!=1)return 0;
#ifdef WATCH206_MUSIC
    if(!music_voice_acquire())return 0;
#endif
    esp_codec_dev_handle_t mic=audio_mic_acquire();
    if(!mic){
#ifdef WATCH206_MUSIC
        music_voice_release();
#endif
        return 0;
    }
    esp_codec_dev_sample_info_t fs={.sample_rate=AUDIO_RATE,.channel=2,.bits_per_sample=16};
    size_t bytes=0;
    if(voice_check(-1)==1 && esp_codec_dev_open(mic,&fs)==ESP_CODEC_DEV_OK){
        esp_codec_dev_set_in_gain(mic,30.0f);
        int16_t stereo[640];
        uint64_t start=mono_ms();
        int sec=-1;
        while(bytes<VOICE_BYTES && mono_ms()-start<10000){
            int elapsed=(mono_ms()-start)/1000;
            int state=voice_check(sec==elapsed?-1:elapsed);
            sec=elapsed;
            if(state!=1){if(state!=2)bytes=0;break;}
            if(esp_codec_dev_read(mic,stereo,sizeof stereo)!=ESP_CODEC_DEV_OK){bytes=0;break;}
            for(int i=0;i<320;i++){
                int16_t sample=((int)stereo[i*2]+stereo[i*2+1])/2;
                memcpy(dest+bytes,&sample,2);bytes+=2;
            }
        }
        mbedtls_platform_zeroize(stereo,sizeof stereo);
        esp_codec_dev_close(mic);
    }
    audio_mic_release();
#ifdef WATCH206_MUSIC
    music_voice_release();
#endif
    return bytes>=12800?bytes:0;
}
static bool voice_cipher(mbedtls_gcm_context *ctx){
    const char purpose[]="watch206-voice-v1";
    uint8_t key[32];
    mbedtls_gcm_init(ctx);
    bool ok=mcpw_hmac(wrist_key,purpose,sizeof purpose-1,NULL,key) &&
            mbedtls_gcm_setkey(ctx,MBEDTLS_CIPHER_ID_AES,key,256)==0;
    mbedtls_platform_zeroize(key,sizeof key);
    return ok;
}
static bool voice_review(const char *encoded,char text[513]){
    uint8_t packet[540];
    size_t size=0;
    if(!encoded || mbedtls_base64_decode(packet,sizeof packet,&size,(const unsigned char *)encoded,strlen(encoded)) ||
       size<=28)return false;
    mbedtls_gcm_context ctx;
    bool ok=voice_cipher(&ctx) &&
        !mbedtls_gcm_auth_decrypt(&ctx,size-28,packet,12,(const unsigned char *)"review",6,
                                  packet+size-16,16,packet+12,(unsigned char *)text);
    mbedtls_gcm_free(&ctx);
    text[size-28]=0;
    return ok && strlen(text)==size-28;
}
static esp_err_t voice_send(httpd_req_t *r,const char *auth,uint8_t *pcm,size_t len){
    uint8_t *packet=heap_caps_malloc(len+28,MALLOC_CAP_SPIRAM);
    if(!packet)return ESP_FAIL;
    esp_fill_random(packet,12);
    mbedtls_gcm_context ctx;
    esp_err_t result=ESP_FAIL;
    if(voice_cipher(&ctx) &&
       !mbedtls_gcm_crypt_and_tag(&ctx,MBEDTLS_GCM_ENCRYPT,len,packet,12,(const unsigned char*)auth,strlen(auth),
                                 pcm,packet+12,16,packet+12+len)){
        httpd_resp_set_type(r,"application/octet-stream");
        httpd_resp_set_hdr(r,"Connection","close");
        result=httpd_resp_send(r,(const char *)packet,len+28);
    }
    mbedtls_gcm_free(&ctx);
    free(packet);
    return result;
}
// A signed voice request can open a card, never start audio by itself.
// Returns NULL for normal JSON results. Audio stays inside the local bridge.
static uint8_t *voice_prompt(cJSON *rpc,cJSON *out,size_t *length){
    cJSON *params=cJSON_GetObjectItemCaseSensitive(rpc,"params");
    const char *msg=wrist_str(params,"message");
    cJSON *wait=cJSON_GetObjectItemCaseSensitive(params,"seconds");
    bool review=cJSON_IsString(cJSON_GetObjectItemCaseSensitive(params,"review"));
    char text[513]={0};
    const char *record_labels[]={"键盘","取消","",""};
    const char *review_labels[]={"确认发送","重说","键盘","取消"};
    if(!cJSON_IsNumber(wait) || wait->valueint<1 || wait->valueint>50)return NULL;
    if(review){
        if(!voice_review(wrist_str(params,"review"),text))return NULL;
        msg=text;
    }
    if(!msg || !*msg || strlen(msg)>2048 || !lvgl_port_lock(300))return NULL;
    bool opened=card_open(msg,review?review_labels:record_labels,4,false,false,wait->valueint,review);
    if(opened){
        lv_label_set_text(lv_obj_get_child(card.root,0),review?"CODEX  /  核对文字":"CODEX  /  语音回复");
        if(!review)voice_buttons();
    }
    lvgl_port_unlock();
    mbedtls_platform_zeroize(text,sizeof text);
    if(!opened){cJSON_AddStringToObject(out,"status","busy");return NULL;}
    uint8_t *pcm=NULL;
    for(;;){
        vTaskDelay(pdMS_TO_TICKS(20));
        if(!lvgl_port_lock(100))continue;
        if(!atomic_load(&wrist_active) || mono_ms()>=card.deadline || alert_active() || notice_locked() || watch_asleep())
            card_close(-1);
        if(!card.root){
            int i=card.choice;
            card.waiting=false;
            lvgl_port_unlock();
            const char *status="cancelled";
            if(review)status=i==0?"confirmed":i==1?"retry":i==2?"keyboard":"cancelled";
            else if(i==0)status="keyboard";
            else if(i==-2)status="retry";
            cJSON_AddStringToObject(out,"status",status);
            return NULL;
        }
        if(review || voice_state==0){lvgl_port_unlock();continue;}
        lvgl_port_unlock();
        pcm=heap_caps_malloc(VOICE_BYTES,MALLOC_CAP_SPIRAM);
        *length=pcm?voice_capture(pcm):0;
        while(!lvgl_port_lock(100))vTaskDelay(1);
        bool valid=card.root && mono_ms()<card.deadline && (voice_state==1||voice_state==2) &&
                   atomic_load(&wrist_active) && !alert_active() && !notice_locked() && !watch_asleep();
        if(card.root){
            if(voice_state==1)lv_indev_wait_release(input);
            card_close(valid?-2:-1);
        }
        if(valid && *length){
            card.waiting=false;
            lvgl_port_unlock();
            return pcm;
        }
        lvgl_port_unlock();
        if(pcm){mbedtls_platform_zeroize(pcm,VOICE_BYTES);free(pcm);}
    }
}
