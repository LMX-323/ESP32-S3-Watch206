// Included by wrist.inc. Only use the existing paired station, never start a radio.
#ifdef ESP_PLATFORM
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#ifdef CONFIG_FREERTOS_TASK_CREATE_ALLOW_EXT_MEM
#include "freertos/idf_additions.h"
#include "esp_heap_caps.h"
#endif
#endif
#include "weather_data.h"

enum { WEATHER_LIMIT=8192, WEATHER_REFRESH=1800000, WEATHER_RETRY=300000, WEATHER_TTL=3600000 };
static TaskHandle_t weather_task;
// Only the USB/radio loop starts or signals the worker.
static uint64_t weather_start_retry;
static unsigned weather_start_failures;
static unsigned weather_updates;
static atomic_int weather_http_status;
static uint64_t weather_updated;
static weather_reading weather_last;

static bool weather_fetch(weather_reading *reading){
    atomic_store(&weather_http_status,-1);
    const esp_http_client_config_t config={
        .url="https://wttr.in/?format=j2",
        .crt_bundle_attach=esp_crt_bundle_attach,
        .timeout_ms=12000,
        .disable_auto_redirect=true,
    };
    esp_http_client_handle_t client=esp_http_client_init(&config);
    if(!client)return false;
    char *body=NULL;
    int count=0;
    if(esp_http_client_open(client,0)==ESP_OK){
        int64_t length=esp_http_client_fetch_headers(client);
        atomic_store(&weather_http_status,esp_http_client_get_status_code(client));
        if(length>=0 && length<=WEATHER_LIMIT && esp_http_client_get_status_code(client)==200){
            body=malloc(WEATHER_LIMIT+1);
            if(body){
                count=esp_http_client_read_response(client,body,WEATHER_LIMIT+1);
                if(count>WEATHER_LIMIT || !esp_http_client_is_complete_data_received(client))count=0;
            }
        }
    }
    esp_http_client_cleanup(client);
    bool ok=false;
    if(count>0){
        body[count]=0;
        ok=weather_parse(body,count,reading);
    }
    free(body);
    return ok;
}

static void weather_loop(void *arg){
    bool enabled=false;
    uint32_t signal;
    uint64_t next=0,expires=0;
    for(;;){
        uint64_t now=mono_ms();
        if(expires && now>=expires){
            if(lvgl_port_lock(0)){
                watch_weather(0,0,false);
                lvgl_port_unlock();
            }
            expires=0;
        }
        if(enabled && now>=next){
            esp_netif_ip_info_t info={0};
            if(esp_netif_get_ip_info(wrist_net,&info)!=ESP_OK || !info.ip.addr){
                next=now+5000; // waiting for DHCP
                continue;
            }
            weather_reading reading;
            bool ok=weather_fetch(&reading);
            // A stop or a new pairing during HTTPS invalidates the old reply.
            if(xTaskNotifyWait(0,UINT32_MAX,&signal,0)==pdTRUE){
                enabled=signal!=0;
                next=0;
                continue;
            }
            now=mono_ms();
            if(ok && lvgl_port_lock(0)){
                weather_last=reading;
                weather_updated=now;
                weather_updates++;
                watch_weather(reading.sky,reading.celsius,true);
                lvgl_port_unlock();
                expires=now+WEATHER_TTL;
                next=now+WEATHER_REFRESH;
            }else{
                ESP_LOGW(TAG,"Weather unavailable, retry in 5 min");
                next=now+WEATHER_RETRY;
            }
            continue;
        }
        uint64_t wake=enabled?next:UINT64_MAX;
        if(expires && expires<wake)wake=expires;
        TickType_t wait=wake==UINT64_MAX?portMAX_DELAY:pdMS_TO_TICKS(wake-now)+1;
        if(xTaskNotifyWait(0,UINT32_MAX,&signal,wait)==pdTRUE){
            enabled=signal!=0;
            next=0;
        }
    }
}

static void weather_session(bool enabled){
    weather_start_retry=0;
    if(!weather_task && enabled){
#ifdef CONFIG_FREERTOS_TASK_CREATE_ALLOW_EXT_MEM
        // BLE and Wi-Fi leave little contiguous internal RAM. Keep the TCB
        // internal, but put the worker stack in PSRAM. No flash writes here.
        BaseType_t started=xTaskCreateWithCaps(weather_loop,"weather",12288,NULL,2,
                                             &weather_task,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
#else
        BaseType_t started=xTaskCreate(weather_loop,"weather",8192,NULL,2,&weather_task);
#endif
        if(started!=pdPASS){
            weather_task=NULL;
            weather_start_failures++;
            weather_start_retry=mono_ms()+15000;
            ESP_LOGW(TAG,"Cannot start weather task, retry in 15 s");
            return;
        }
    }
    if(weather_task)xTaskNotify(weather_task,enabled,eSetValueWithOverwrite);
}

static void weather_poll_start(void){
    if(weather_start_retry && mono_ms()>=weather_start_retry)weather_session(true);
}
