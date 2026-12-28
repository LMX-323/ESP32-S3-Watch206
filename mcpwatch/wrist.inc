// Watch206 transport for MCPWatch. The USB console provisions one RAM-only session.
// Only the HTTP server task uses the request cache. No unauthenticated discovery.
#include "esp_http_server.h"
#include "cJSON.h"
#include "upstream/mcpw_sign.h"
#include <stdatomic.h>
#include "card.inc"
static esp_netif_t *wrist_net;
#include "weather.inc"
static httpd_handle_t wrist_http;
static atomic_bool wrist_active;
static char wrist_key[65];
static int64_t wrist_offset;
static uint64_t wrist_expiry;
static struct {long long until;char nonce[17];} seen[48];

static bool wrist_accept(const char *uri,const char *auth,const char *body){
    long long ts=0,now=wrist_offset+(int64_t)(mono_ms()/1000);
    if(!atomic_load(&wrist_active) || mono_ms()>=wrist_expiry || strncmp(uri,"/mcp?r=",7) || strlen(uri)!=23 ||
       strspn(uri+7,"0123456789abcdef")!=16 ||
       !mcpw_request_ok(wrist_key,auth,"POST",uri,body,&ts) || ts<now-30 || ts>now+30)return false;
    int slot=-1;
    for(int i=0;i<48;i++){
        if(seen[i].until<now)slot=i;
        else if(!strcmp(seen[i].nonce,uri+7))return false;
    }
    if(slot<0)return false;
    seen[slot].until=ts+30;
    memcpy(seen[slot].nonce,uri+7,17);
    return true;
}
static const char *wrist_str(cJSON *obj,const char *key){
    return cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(obj,key));
}
#ifdef WATCH206_VOICE
#include "voice.inc"
#endif
static void wrist_dispatch(cJSON *rpc,cJSON *out){
    const char *method=wrist_str(rpc,"method");
    if(!method)return;
    if(!strcmp(method,"ping")){
        cJSON_AddStringToObject(out,"status","online");
#ifdef WATCH206_VOICE
        cJSON_AddBoolToObject(out,"voice",true);
#endif
        return;
    }
    bool approval=!strcmp(method,"watch206/permission");
    if(!approval && strcmp(method,"tools/call"))return;
    cJSON *params=cJSON_GetObjectItemCaseSensitive(rpc,"params");
    const char *name=wrist_str(params,"name");
    cJSON *args=cJSON_GetObjectItemCaseSensitive(params,"arguments");
    const char *msg=wrist_str(args,"message");
    if(!name || !msg || !*msg || strlen(msg)>2048)return;
    bool edit=!strcmp(name,"ask_text"),notify=!strcmp(name,"notify");
    if((approval || (!edit&&!notify)) && strcmp(name,"ask_choice"))return;
    const char *labels[4]={"长按允许","拒绝","回电脑审批",NULL};
    int n=0;
    if(approval)n=3;
    else if(!notify&&!edit){
        cJSON *list=cJSON_GetObjectItemCaseSensitive(args,"buttons");
        if(!cJSON_IsArray(list) || (n=cJSON_GetArraySize(list))<1 || n>4)return;
        for(int i=0;i<n;i++){
            labels[i]=cJSON_GetStringValue(cJSON_GetArrayItem(list,i));
            if(!labels[i] || !*labels[i] || strlen(labels[i])>24)return;
        }
    }
    cJSON *dur=cJSON_GetObjectItemCaseSensitive(args,notify?"seconds":"timeout_seconds");
    int seconds=cJSON_IsNumber(dur)?dur->valueint:(notify?10:45);
    if(seconds<1 || seconds>60)return;
    bool quiet=notify && cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(args,"quiet"));
    if(!lvgl_port_lock(500))return;
    bool opened=card_open(msg,labels,n,edit,approval,seconds,quiet);
    lvgl_port_unlock();
    if(!opened){cJSON_AddStringToObject(out,"status","busy");return;}
    if(notify){cJSON_AddStringToObject(out,"status","shown");return;}
    for(;;){
        vTaskDelay(pdMS_TO_TICKS(60));
        if(!lvgl_port_lock(250))continue;
        if(!atomic_load(&wrist_active) || mono_ms()>=card.deadline)card_close(-1);
        if(card.root){lvgl_port_unlock();continue;}
        int index=card.choice;
        card.waiting=false;
        if(index<0)cJSON_AddStringToObject(out,"status","timeout");
        else{
            cJSON_AddStringToObject(out,"status","answered");
            if(edit){
                cJSON_AddStringToObject(out,"text",card.text);
                memset(card.text,0,sizeof card.text);
            }else{
                const char *buttons[]={"Allow","Deny","Ask in terminal"};
                cJSON_AddStringToObject(out,"button",approval?buttons[index]:labels[index]);
                cJSON_AddNumberToObject(out,"index",index);
            }
        }
        lvgl_port_unlock();
        return;
    }
}
static esp_err_t wrist_request(httpd_req_t *r){
    char auth[128],sig[65];
    if(!r->content_len || r->content_len>4096 ||
       httpd_req_get_hdr_value_str(r,"Authorization",auth,sizeof auth)!=ESP_OK)return ESP_FAIL;
    char *body=calloc(1,r->content_len+1);
    if(!body)return ESP_FAIL;
    size_t got=0;
    while(got<r->content_len){
        int n=httpd_req_recv(r,body+got,r->content_len-got);
        if(n<=0){free(body);return ESP_FAIL;}
        got+=n;
    }
    if(strlen(body)!=got || !wrist_accept(r->uri,auth,body)){
        free(body);
        httpd_resp_send_err(r,HTTPD_403_FORBIDDEN,"Session invalid");
        return ESP_FAIL;
    }
    cJSON *rpc=cJSON_ParseWithOpts(body,NULL,true);
    free(body);
    cJSON *reply=cJSON_CreateObject();
    cJSON *id=cJSON_GetObjectItemCaseSensitive(rpc,"id");
    if(!reply || !cJSON_IsNumber(id)){cJSON_Delete(rpc);cJSON_Delete(reply);return ESP_FAIL;}
    cJSON_AddStringToObject(reply,"jsonrpc","2.0");
    cJSON_AddNumberToObject(reply,"id",id->valuedouble);
    cJSON *result=cJSON_AddObjectToObject(reply,"result");
    cJSON *out=cJSON_AddObjectToObject(result,"structuredContent");
#ifdef WATCH206_VOICE
    const char *method=wrist_str(rpc,"method");
    if(out && method && !strcmp(method,"watch206/voice")){
        size_t length=0;
        uint8_t *pcm=voice_prompt(rpc,out,&length);
        if(pcm){
            cJSON_Delete(reply);cJSON_Delete(rpc);
            esp_err_t sent=voice_send(r,auth,pcm,length);
            mbedtls_platform_zeroize(pcm,length);
            free(pcm);
            return sent;
        }
    }else
#endif
    if(out)wrist_dispatch(rpc,out);
    if(!wrist_str(out,"status"))cJSON_AddStringToObject(out,"status","error");
    char *payload=cJSON_PrintUnformatted(reply);
    cJSON_Delete(reply);cJSON_Delete(rpc);
    if(!payload || !mcpw_answer_sig(wrist_key,auth,200,payload,sig)){cJSON_free(payload);return ESP_FAIL;}
    httpd_resp_set_type(r,"application/json");
    httpd_resp_set_hdr(r,"X-MCPWatch-Sig",sig);
    httpd_resp_set_hdr(r,"Connection","close");
    esp_err_t ret=httpd_resp_sendstr(r,payload);
    cJSON_free(payload);
    return ret;
}
static void wrist_stop(void){
    if(!atomic_exchange(&wrist_active,false))return;
    weather_session(false);
    if(wrist_http){httpd_stop(wrist_http);wrist_http=NULL;}
    esp_wifi_stop();esp_wifi_deinit();
    memset(wrist_key,0,sizeof wrist_key);
    memset(seen,0,sizeof seen);
    if(lvgl_port_lock(500)){card_close(-1);lvgl_port_unlock();}
}
static bool unhex_wifi(char *v,uint8_t *dest,size_t lo,size_t hi){
    size_t len=strlen(v);
    if(len%2 || len<lo*2 || len>hi*2 || !hex_key(v,len))return false;
    for(size_t j=0;j<len;j+=2){
        char b[]={v[j],v[j+1],0};
        if(!(dest[j/2]=(uint8_t)strtol(b,NULL,16)))return false;
    }
    return true;
}
static bool wrist_begin(char **v){
    wifi_config_t sta={0};
    if(listener>=0 || wifi_init || atomic_load(&wrist_active) || !hex_key(v[3],64) ||
       strlen(v[4])!=10 || strspn(v[4],"0123456789")!=10 ||
       !unhex_wifi(v[1],sta.sta.ssid,1,32) || !unhex_wifi(v[2],sta.sta.password,8,63))return false;
    sta.sta.threshold.authmode=WIFI_AUTH_WPA2_PSK;
    sta.sta.scan_method=WIFI_ALL_CHANNEL_SCAN;
    sta.sta.failure_retry_cnt=3;
#ifdef WATCH206_WIRELESS
    if(!wireless_net())return false;
#else
    if(!wrist_net){
        esp_err_t err=esp_netif_init();
        if(err!=ESP_OK && err!=ESP_ERR_INVALID_STATE)return false;
        err=esp_event_loop_create_default();
        if(err!=ESP_OK && err!=ESP_ERR_INVALID_STATE)return false;
        wrist_net=esp_netif_create_default_wifi_sta();
        if(!wrist_net)return false;
    }
#endif
    wifi_init_config_t init=WIFI_INIT_CONFIG_DEFAULT();
    init.nvs_enable=false;
    if(esp_wifi_init(&init)!=ESP_OK)return false;
    memcpy(wrist_key,v[3],65);
    wrist_offset=strtoll(v[4],NULL,10)-(int64_t)(mono_ms()/1000);
    wrist_expiry=mono_ms()+8ULL*3600000;
    atomic_store(&wrist_active,true);
    httpd_config_t cfg=HTTPD_DEFAULT_CONFIG();
    cfg.stack_size=10240;cfg.max_open_sockets=3;cfg.lru_purge_enable=true;
    cfg.recv_wait_timeout=3;cfg.send_wait_timeout=3;
    httpd_uri_t route={.uri="/mcp",.method=HTTP_POST,.handler=wrist_request};
    if(esp_wifi_set_storage(WIFI_STORAGE_RAM)!=ESP_OK || esp_wifi_set_mode(WIFI_MODE_STA)!=ESP_OK ||
       esp_wifi_set_config(WIFI_IF_STA,&sta)!=ESP_OK || esp_wifi_start()!=ESP_OK ||
       esp_wifi_connect()!=ESP_OK || httpd_start(&wrist_http,&cfg)!=ESP_OK ||
       httpd_register_uri_handler(wrist_http,&route)!=ESP_OK){
        wrist_stop();
        return false;
    }
    weather_session(true);
    return true;
}
