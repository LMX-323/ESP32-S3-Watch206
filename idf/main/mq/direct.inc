// ESP-IDF 5.5.5 built-in ESP-MQTT. The worker owns the client's entire
// lifetime. Never stop/destroy from an MQTT event or under the LVGL lock.
#include "mqtt_client.h"
#include "esp_crt_bundle.h"
static TaskHandle_t mq_task;
static QueueHandle_t mq_wifi_out;
static atomic_bool mq_want_wifi,mq_fault,mq_online;
static atomic_uint mq_attempt;
static mq_frame mq_direct_rx;
static int mq_total,mq_sub_ids[3],mq_grants;
static bool mq_profile(void){
    return MQ_HOST[0] && MQ_USERNAME[0] && MQ_PASSWORD[0] && MQ_PORT>0 && MQ_PORT<=65535 &&
        !strpbrk(MQ_HOST,"/@?# ") && strlen(MQ_DEVICE)>0 && strlen(MQ_DEVICE)<=24 &&
        strspn(MQ_DEVICE,"abcdefghijklmnopqrstuvwxyz0123456789-")==strlen(MQ_DEVICE);
}
static void mq_event(void *arg,esp_event_base_t base,int32_t id,void *value){
    esp_mqtt_event_handle_t e=value;
    unsigned gen=(unsigned)(uintptr_t)arg;
    if(!atomic_load(&mq_want_wifi) || atomic_load(&mq_mode)!=MQ_WIFI ||
       gen!=atomic_load(&mq_epoch))return;
    switch(id){
    case MQTT_EVENT_CONNECTED:
        mq_grants=0;
        for(int i=0;i<3;i++){
            mq_sub_ids[i]=esp_mqtt_client_subscribe(e->client,mq_down[i+1],1);
            if(mq_sub_ids[i]<0)atomic_store(&mq_fault,true);
        }
        break;
    case MQTT_EVENT_SUBSCRIBED:
        if(e->error_handle && e->error_handle->error_type==MQTT_ERROR_TYPE_SUBSCRIBE_FAILED){
            atomic_store(&mq_fault,true);break;
        }
        for(int i=0;i<3;i++)if(e->msg_id==mq_sub_ids[i])mq_grants|=1<<i;
        if(mq_grants==7 && !atomic_load(&mq_fault))atomic_store(&mq_online,true);
        break;
    case MQTT_EVENT_DISCONNECTED:
    case MQTT_EVENT_ERROR:
        atomic_store(&mq_online,false);atomic_store(&mq_fault,true);
        atomic_compare_exchange_strong(&mq_epoch,&gen,gen+1);
        break;
    case MQTT_EVENT_DATA:{
        if(atomic_load(&mq_fault))return;
        int route=mq_topic(e->topic,e->topic_len);
        int rc=mq_chunk(&mq_direct_rx,&mq_total,route,e->retain,e->current_data_offset,
                        e->total_data_len,e->data,e->data_len);
        if(rc>0){
            mq_direct_rx.epoch=gen;
            if(xQueueSend(mq_in,&mq_direct_rx,0)!=pdTRUE)rc=-1;
            mq_direct_rx.route=0;
        }
        if(rc<0)atomic_fetch_add(&mq_drop,1);
        break;
    }
    default:break;
    }
    // Wake a sleeping lifetime worker on state/fault changes, not on every
    // MQTT data fragment. mq_send notifies when it enqueues a reply.
    if(mq_task && (id==MQTT_EVENT_CONNECTED || id==MQTT_EVENT_SUBSCRIBED ||
       id==MQTT_EVENT_DISCONNECTED || id==MQTT_EVENT_ERROR))xTaskNotifyGive(mq_task);
}
static esp_mqtt_client_handle_t mq_start(unsigned gen){
    esp_mqtt_client_config_t c={
        .broker.address={.hostname=MQ_HOST,.port=MQ_PORT,.transport=MQTT_TRANSPORT_OVER_SSL},
#ifdef MQ_CA_PEM
        .broker.verification.certificate=MQ_CA_PEM,
#else
        .broker.verification.crt_bundle_attach=esp_crt_bundle_attach,
#endif
        .credentials={.client_id="watch206-" MQ_DEVICE,.username=MQ_USERNAME,.authentication.password=MQ_PASSWORD},
        .session={.keepalive=240,.protocol_ver=MQTT_PROTOCOL_V_3_1_1},
        .network={.disable_auto_reconnect=true,.timeout_ms=5000},
        .task.stack_size=7168,.buffer.size=1024,.outbox.limit=4096
    };
    esp_mqtt_client_handle_t h=esp_mqtt_client_init(&c);
    if(h && (esp_mqtt_client_register_event(h,ESP_EVENT_ANY_ID,mq_event,(void *)(uintptr_t)gen)!=ESP_OK ||
             esp_mqtt_client_start(h)!=ESP_OK)){
        esp_mqtt_client_destroy(h);return NULL;
    }
    return h;
}
// Adapted from xiaozhi MqttProtocol: gated, delayed reconnect, no timer
// backlog on resume. B16 owns power, Wi-Fi association and ANCS.
static void mq_worker(void *arg){
    esp_mqtt_client_handle_t h=NULL;
    uint64_t retry=0,deadline=0;
    unsigned failures=0,gen=0;
    for(;;){
        bool want=atomic_load(&mq_want_wifi);
        uint64_t now=mono_ms();
        bool ready=atomic_load(&mq_online);
        if(h && (!want || gen!=atomic_load(&mq_epoch) || atomic_load(&mq_fault) || (!ready && now>=deadline))){
            esp_mqtt_client_destroy(h);h=NULL;
            atomic_store(&mq_online,false);
            if(atomic_load(&mq_mode)==MQ_WIFI)atomic_compare_exchange_strong(&mq_epoch,&gen,gen+1);
            retry=mono_ms()+(2000u<<failures);
            if(failures<5)failures++;
        }
        if(!want){
            retry=0;failures=0;atomic_store(&mq_attempt,0);
            ulTaskNotifyTake(pdTRUE,portMAX_DELAY);continue;
        }
        if(!h && now>=retry){
            mq_direct_rx=(mq_frame){0};
            atomic_store(&mq_fault,false);
            gen=atomic_load(&mq_epoch);h=mq_start(gen);deadline=now+20000;
            if(!h){retry=now+30000;failures=1;}
        }
        if(h && atomic_load(&mq_online)){
            failures=0;
            mq_frame f;
            if(xQueueReceive(mq_wifi_out,&f,0)==pdTRUE){
                int64_t wall=wall_ms()/1000;
                if(wall && wall<f.deadline && f.epoch==gen && gen==atomic_load(&mq_epoch) &&
                   atomic_load(&mq_want_wifi) &&
                   esp_mqtt_client_enqueue(h,f.route==MQ_MESSAGE?MQ_ROOT "up/reply":MQ_ROOT "up/ack",
                       f.data,f.len,1,0,true)>=0)atomic_fetch_add(&mq_tx,1);
                else atomic_fetch_add(&mq_drop,1);
            }
        }
        atomic_store(&mq_attempt,failures);
        bool queued=h && atomic_load(&mq_online) && uxQueueMessagesWaiting(mq_wifi_out)>0;
        unsigned wait=policy_mqtt_wait(atomic_load(&network_saving),h && atomic_load(&mq_online),
            queued, h && (atomic_load(&mq_fault) || gen!=atomic_load(&mq_epoch)));
        if(!wait)continue; // Drain a burst even when notifications coalesce.
        ulTaskNotifyTake(pdTRUE,pdMS_TO_TICKS(wait));
    }
}
static void mq_direct(bool enable){
    if(enable && !mq_task){
        if(!mq_wifi_out)mq_wifi_out=xQueueCreate(4,sizeof(mq_frame));
        if(!mq_wifi_out || xTaskCreateWithCaps(mq_worker,"mq_life",6144,NULL,2,&mq_task,
             MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT)!=pdPASS){mq_task=NULL;return;}
    }
    if(atomic_exchange(&mq_want_wifi,enable)!=enable){
        if(!enable){
            atomic_store(&mq_online,false);
            if(atomic_load(&mq_mode)==MQ_WIFI)atomic_fetch_add(&mq_epoch,1);
        }
        if(mq_task)xTaskNotifyGive(mq_task);
    }
}
