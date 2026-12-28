// The lab worker serializes start/stop and advertising. GAP callbacks only
// report state, so a disconnect during shutdown cannot restart advertising.
#include "esp_mac.h"
#include "nimble/nimble_port.h"
#include "host/ble_hs.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"
#include "services/bas/ble_svc_bas.h"

static atomic_bool phone_synced,phone_connected;
static bool phone_running,phone_broken;
static uint64_t phone_started;
#ifdef WATCH206_IOS
#include "ios_client.inc"
#ifdef WATCH206_MQTT
#include "mq/radio.inc"
#include "mq/direct.inc"
#include "mq/session.inc"
#endif
void ble_store_config_init(void);
#endif

static void phone_reset(int reason){
#ifdef WATCH206_IOS
#ifdef WATCH206_MQTT
    mq_unlink();
#endif
    ios_clear();
#endif
    atomic_store(&phone_synced,false);
    atomic_store(&phone_connected,false);
}
static void phone_sync(void){
#ifdef WATCH206_IOS
    ios_has_bond();
#endif
    atomic_store(&phone_synced,true);
}
static int phone_gap(struct ble_gap_event *e,void *arg){
    if(e->type==BLE_GAP_EVENT_CONNECT)atomic_store(&phone_connected,e->connect.status==0);
    if(e->type==BLE_GAP_EVENT_DISCONNECT)atomic_store(&phone_connected,false);
#ifdef WATCH206_IOS
#ifdef WATCH206_MQTT
    mq_gap(e);
#endif
    return ios_gap(e);
#else
    return 0;
#endif
}
static void phone_task(void *arg){
    nimble_port_run();
    vTaskDelete(NULL);
}
static bool phone_start(char name[20]){
    uint8_t mac[6];
    if(esp_read_mac(mac,ESP_MAC_BT)!=ESP_OK)return false;
    snprintf(name,20,"Watch206-%02X%02X",mac[4],mac[5]);
#ifdef WATCH206_IOS
    if(!ios_out)ios_out=xQueueCreate(IOS_QUEUE,sizeof(ios_message));
    if(!ios_actions)ios_actions=xQueueCreate(IOS_QUEUE,sizeof(uint32_t));
    if(!ios_out || !ios_actions || !ready)return false;
    ios_clear();
#endif
    if(nimble_port_init()!=ESP_OK)return false;
    ble_hs_cfg.sync_cb=phone_sync;
    ble_hs_cfg.reset_cb=phone_reset;
#ifdef WATCH206_IOS
    ble_hs_cfg.sm_io_cap=BLE_SM_IO_CAP_DISP_ONLY;
    ble_hs_cfg.sm_bonding=1;
    ble_hs_cfg.sm_mitm=1;
    ble_hs_cfg.sm_sc=1;
    ble_hs_cfg.sm_our_key_dist=BLE_SM_PAIR_KEY_DIST_ENC|BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.sm_their_key_dist=BLE_SM_PAIR_KEY_DIST_ENC|BLE_SM_PAIR_KEY_DIST_ID;
    ble_store_config_init();
#ifdef WATCH206_MQTT
    ble_npl_event_init(&ios_timer,mq_host_pump,NULL);
#else
    ble_npl_event_init(&ios_timer,ios_pump,NULL);
#endif
#endif
    ble_svc_gap_init();
    ble_svc_gatt_init();
    ble_svc_bas_init();
    if(
#ifdef WATCH206_MQTT
       mq_register() ||
#endif
       ble_svc_gap_device_name_set(name) ||
       xTaskCreatePinnedToCore(phone_task,"phone",CONFIG_BT_NIMBLE_HOST_TASK_STACK_SIZE,
             NULL,configMAX_PRIORITIES-4,NULL,CONFIG_BT_NIMBLE_PINNED_TO_CORE)!=pdPASS){
#ifdef WATCH206_IOS
        ble_npl_event_deinit(&ios_timer);
#endif
        nimble_port_deinit();
        return false;
    }
    phone_started=mono_ms();
    phone_running=true;
    return true;
}
static bool phone_advertise(const char *name){
    uint8_t addr_type;
    if(ble_hs_id_infer_auto(0,&addr_type))return false;
#ifdef WATCH206_MQTT
    if(atomic_load(&mq_mode)==MQ_BLE)return mq_advertise(addr_type,name,phone_gap);
#endif
    ble_uuid16_t battery=BLE_UUID16_INIT(BLE_SVC_BAS_UUID16);
    struct ble_hs_adv_fields fields={
        .flags=BLE_HS_ADV_F_DISC_GEN|BLE_HS_ADV_F_BREDR_UNSUP,
#ifdef WATCH206_IOS
        .sol_uuids128=&ios_service,.sol_num_uuids128=1,
#else
        .name=(const uint8_t *)name,.name_len=strlen(name),.name_is_complete=1,
#endif
        .uuids16=&battery,.num_uuids16=1,.uuids16_is_complete=1
    };
#ifdef WATCH206_IOS
    struct ble_hs_adv_fields response={.name=(const uint8_t *)name,
        .name_len=strlen(name),.name_is_complete=1};
    if(ble_gap_adv_rsp_set_fields(&response))return false;
#endif
    struct ble_gap_adv_params params={.conn_mode=BLE_GAP_CONN_MODE_UND,
        .disc_mode=BLE_GAP_DISC_MODE_GEN,.itvl_min=320,.itvl_max=400};
    return !ble_gap_adv_set_fields(&fields) &&
           !ble_gap_adv_start(addr_type,NULL,BLE_HS_FOREVER,&params,phone_gap,NULL);
}
static ble_phase phone_poll(bool want,unsigned battery,char name[20]){
    if(!want){
        if(phone_running){
            if(nimble_port_stop())return BLE_FAILED;
            phone_running=false;
            phone_reset(0);
#ifdef WATCH206_IOS
            ble_npl_event_deinit(&ios_timer);
            atomic_store(&ios_forget,false);
#endif
            if(nimble_port_deinit()!=ESP_OK)phone_broken=true;
        }
        name[0]=0;
        return phone_broken?BLE_FAILED:BLE_OFF;
    }
    if(phone_broken)return BLE_FAILED;
    if(!phone_running && !phone_start(name))return BLE_FAILED;
    if(!atomic_load(&phone_synced))return mono_ms()-phone_started>7000?BLE_FAILED:BLE_BOOT;
#ifdef WATCH206_IOS
    if(!ble_npl_event_is_queued(&ios_timer))
        ble_npl_eventq_put(nimble_port_get_dflt_eventq(),&ios_timer);
#endif
    if(battery<=100)ble_svc_bas_battery_level_set(battery);
    if(atomic_load(&phone_connected))return BLE_LINK;
    if(ble_gap_adv_active() || phone_advertise(name))return BLE_READY;
    return BLE_FAILED;
}
