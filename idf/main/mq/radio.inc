// Lab owns the mode. Each callback owns its stream. Only bounded copies and
// atomic generation numbers cross the host, MQTT worker and lab task.
#include "protocol.h"
#include "host/ble_att.h"
static QueueHandle_t mq_in,mq_out;
static atomic_uint mq_epoch,mq_tx,mq_drop;
static atomic_int mq_mode,mq_mtu;
static atomic_bool mq_ccc,mq_reopen;
static uint16_t mq_tx_handle;
static mq_stream mq_ble_rx;
static bool mq_scan_adv;
static uint64_t mq_scan_until;

#define MQ_NUS(n) BLE_UUID128_INIT(0x9e,0xca,0xdc,0x24,0x0e,0xe5,0xa9,0xe0,0x93,0xf3,0xa3,0xb5,n,0,0x40,0x6e)
static const ble_uuid128_t mq_service=MQ_NUS(1),mq_input=MQ_NUS(2),mq_output=MQ_NUS(3);
#undef MQ_NUS
static void mq_unlink(void){
    mq_ble_rx=(mq_stream){0};
    atomic_store(&mq_ccc,false);
    atomic_store(&mq_mtu,0);
    if(atomic_load(&mq_mode)==MQ_BLE)atomic_fetch_add(&mq_epoch,1);
}
static bool mq_peer(uint16_t conn){
    struct ble_gap_conn_desc d;
    return conn==ios.conn && ios.secure && !atomic_load(&ios_forget) &&
           !ble_gap_conn_find(conn,&d) && d.sec_state.authenticated &&
           d.sec_state.encrypted && d.sec_state.bonded && d.sec_state.key_size==16;
}
static int mq_access(uint16_t conn,uint16_t attr,struct ble_gatt_access_ctxt *ctx,void *unused){
    if(ctx->op!=BLE_GATT_ACCESS_OP_WRITE_CHR)return BLE_ATT_ERR_READ_NOT_PERMITTED;
    if(atomic_load(&mq_mode)!=MQ_BLE || !mq_peer(conn))return BLE_ATT_ERR_INSUFFICIENT_AUTHEN;
    unsigned gen=atomic_load(&mq_epoch);
    if(atomic_load(&mq_mode)!=MQ_BLE)return BLE_ATT_ERR_INSUFFICIENT_AUTHOR;
    if(mq_ble_rx.frame.epoch!=gen)mq_ble_rx=(mq_stream){0};
    char bytes[MQ_MAX];
    int n=OS_MBUF_PKTLEN(ctx->om);
    if(n<=0 || n>MQ_MAX || os_mbuf_copydata(ctx->om,0,n,bytes)){
        mq_ble_rx=(mq_stream){0};atomic_fetch_add(&mq_drop,1);
        return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    }
    int result=mq_fragment(&mq_ble_rx,bytes,n,mono_ms());
    mq_ble_rx.frame.epoch=gen;
    if(!result)return 0;
    bool config=n==9 && !memcmp(bytes,"GETCONFIG",9);
    bool ok=result>0 && xQueueSend(mq_in,&mq_ble_rx.frame,0)==pdTRUE;
    mq_ble_rx=(mq_stream){0};
    if(config)return 0; // Manual broker configuration only. No secrets in NUS.
    if(ok)return 0;
    atomic_fetch_add(&mq_drop,1);
    return result<0?BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN:BLE_ATT_ERR_INSUFFICIENT_RES;
}
static const struct ble_gatt_chr_def mq_chars_def[]={
    {.uuid=&mq_input.u,.access_cb=mq_access,.min_key_size=16,
     .flags=BLE_GATT_CHR_F_WRITE|BLE_GATT_CHR_F_WRITE_NO_RSP|BLE_GATT_CHR_F_WRITE_ENC|BLE_GATT_CHR_F_WRITE_AUTHEN},
    {.uuid=&mq_output.u,.access_cb=mq_access,.val_handle=&mq_tx_handle,.flags=BLE_GATT_CHR_F_NOTIFY},
    {0}
};
static const struct ble_gatt_svc_def mq_services[]={
    {.type=BLE_GATT_SVC_TYPE_PRIMARY,.uuid=&mq_service.u,.characteristics=mq_chars_def},{0}
};
static int mq_register(void){
    return ble_gatts_count_cfg(mq_services) || ble_gatts_add_svcs(mq_services);
}
static void mq_gap(struct ble_gap_event *e){
    if(e->type==BLE_GAP_EVENT_CONNECT || e->type==BLE_GAP_EVENT_DISCONNECT)mq_unlink();
    if(e->type==BLE_GAP_EVENT_SUBSCRIBE && e->subscribe.attr_handle==mq_tx_handle &&
       e->subscribe.conn_handle==ios.conn){
        atomic_store(&mq_ccc,e->subscribe.cur_notify);
        if(!e->subscribe.cur_notify && atomic_load(&mq_mode)==MQ_BLE)atomic_fetch_add(&mq_epoch,1);
    }
}
static void mq_host_pump(struct ble_npl_event *ev){
    ios_pump(ev);
    if(atomic_load(&mq_mode)!=MQ_BLE){if(mq_ble_rx.frame.len)mq_ble_rx=(mq_stream){0};return;}
    if(mq_ble_rx.frame.len && mono_ms()>=mq_ble_rx.deadline){
        mq_ble_rx=(mq_stream){0};atomic_fetch_add(&mq_drop,1);
    }
    if(atomic_exchange(&mq_reopen,false) && ios.conn!=BLE_HS_CONN_HANDLE_NONE){
        mq_unlink();
        ble_gap_terminate(ios.conn,BLE_ERR_REM_USER_CONN_TERM);
        return;
    }
    int mtu=mq_peer(ios.conn)?ble_att_mtu(ios.conn):0;
    atomic_store(&mq_mtu,mtu);
    mq_frame f;
    if(xQueueReceive(mq_out,&f,0)!=pdTRUE)return;
    int64_t now=wall_ms()/1000;
    if(now && now<f.deadline && f.epoch==atomic_load(&mq_epoch) && atomic_load(&mq_ccc) && f.len<=mtu-3){
        struct os_mbuf *om=ble_hs_mbuf_from_flat(f.data,f.len);
        if(om && !ble_gatts_notify_custom(ios.conn,mq_tx_handle,om)){
            atomic_fetch_add(&mq_tx,1);return;
        }
    }
    atomic_fetch_add(&mq_drop,1);
}
// During explicit discovery keep the complete name in the scan response.
// The 18-byte ANCS solicitation resumes after 60 s. GATT client stays active.
static bool mq_advertise(uint8_t type,const char *name,ble_gap_event_fn *cb){
    struct ble_hs_adv_fields a={.flags=BLE_HS_ADV_F_DISC_GEN|BLE_HS_ADV_F_BREDR_UNSUP,
        .uuids128=&mq_service,.num_uuids128=1,.uuids128_is_complete=1};
    struct ble_hs_adv_fields b={.name=(const uint8_t*)name,.name_len=strlen(name),.name_is_complete=1};
    if(!mq_scan_adv){
        // Legacy ADV 3+18+10, scan response 18. A shortened local name
        // leaves room to solicit ANCS and advertise NUS on reconnect.
        a.name=(const uint8_t*)name;a.name_len=8;
        b=(struct ble_hs_adv_fields){.sol_uuids128=&ios_service,.sol_num_uuids128=1};
    }
    struct ble_gap_adv_params p={.conn_mode=BLE_GAP_CONN_MODE_UND,
        .disc_mode=BLE_GAP_DISC_MODE_GEN,.itvl_min=mq_scan_adv?160:320,.itvl_max=mq_scan_adv?192:400};
    return !ble_gap_adv_set_fields(&a) && !ble_gap_adv_rsp_set_fields(&b) &&
           !ble_gap_adv_start(type,NULL,BLE_HS_FOREVER,&p,cb,NULL);
}
