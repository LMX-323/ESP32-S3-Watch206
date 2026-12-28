// All ANCS state and GATT procedures are owned by the NimBLE host task.
// Only bounded value copies cross to LVGL. No notification text in logs/NVS.
#include "ios_packet.h"
#include "notices.h"
#include "host/ble_gatt.h"
#include "host/ble_sm.h"
#include "host/ble_store.h"
#include "freertos/queue.h"
#include "wireless.h"
static const ble_uuid128_t ios_service=BLE_UUID128_INIT(
    0xd0,0x00,0x2d,0x12,0x1e,0x4b,0x0f,0xa4,0x99,0x4e,0xce,0xb5,0x31,0xf4,0x05,0x79);
static const ble_uuid128_t ios_ns=BLE_UUID128_INIT(
    0xbd,0x1d,0xa2,0x99,0xe6,0x25,0x58,0x8c,0xd9,0x42,0x01,0x63,0x0d,0x12,0xbf,0x9f);
static const ble_uuid128_t ios_ds=BLE_UUID128_INIT(
    0xfb,0x7b,0x7c,0xce,0x6a,0xb3,0x44,0xbe,0xb5,0x4b,0xd6,0x24,0xe9,0xc6,0xea,0x22);
static const ble_uuid128_t ios_cp=BLE_UUID128_INIT(
    0xd9,0xd9,0xaa,0xfd,0xbd,0x9b,0x21,0x98,0xa8,0x49,0xe1,0x45,0xf3,0xd8,0xd1,0x69);
static QueueHandle_t ios_out,ios_actions;
static atomic_uint ios_allowed,ios_acked,ios_failed,ios_removed,ios_matched;
static uint32_t ios_serial;
void ios_dismiss(uint32_t token){
    if(token && ios_actions && xQueueSend(ios_actions,&token,0)!=pdTRUE)
        atomic_fetch_add(&ios_failed,1);
}
static struct ble_npl_event ios_timer;
static atomic_uint ios_status,ios_pin,ios_epoch,ios_delivered,ios_retries,ios_drops;
static atomic_uint ios_lost,ios_last_reason,ios_sleep_rx;
static atomic_bool ios_bonded,ios_forget;
static uint32_t ios_cookie;
typedef struct {uint16_t lo,hi;} ios_range;
typedef struct {uint16_t val,last,ccc;} ios_channel;
enum { FIND_SVC, FIND_GATT, FIND_CHANGE, SUB_CHANGE, FIND_CHARS,
       FIND_DATA, SUB_DATA, FIND_SOURCE, SUB_SOURCE, LISTEN, DETAIL, RETRY, DISMISS };
static struct {
    uint16_t conn,cp;
    ios_range gatt,svc;
    ios_channel changed,ds,ns;
    uint64_t until;
    unsigned op,n,backoff;
    bool secure,ack,complete,cancelled;
    ios_event pending[IOS_QUEUE];
    ios_stream stream;
    struct {uint32_t token,uid;bool sent;} grants[32];
    unsigned cursor;
    bool changed_detail;
} ios;

static void ios_phase_set(ios_phase phase){
    atomic_store(&ios_status,phase);
}
static void ios_clear(void){
    ++ios_cookie;
    memset(&ios,0,sizeof ios);
    ios.conn=BLE_HS_CONN_HANDLE_NONE;
    atomic_store(&ios_pin,0);
    atomic_fetch_add(&ios_epoch,1);
    ios_phase_set(IOS_IDLE);
}
static void ios_retry(void){
    uint16_t conn=ios.conn;
    unsigned backoff=ios.backoff<5?ios.backoff+1:5;
    ios_clear();
    ios.conn=conn;ios.secure=true;ios.backoff=backoff;
    ios.op=RETRY;ios.until=mono_ms()+(500u<<backoff);
    atomic_fetch_add(&ios_retries,1);
    ios_phase_set(IOS_WAIT);
}
static void ios_emit(ios_message *msg){
    msg->session=atomic_load(&ios_epoch);
    if(xQueueSend(ios_out,msg,0)!=pdTRUE){
        atomic_fetch_add(&ios_drops,1);
        ios_retry();
    }
}
static void ios_next(void);
static void ios_advance(unsigned op);
static bool ios_has_bond(void);
static bool ios_valid(uint16_t conn,void *arg){
    return ios.secure && ios.conn==conn && (uintptr_t)arg==ios_cookie;
}
static int ios_services(uint16_t conn,const struct ble_gatt_error *err,
                        const struct ble_gatt_svc *svc,void *arg){
    if(!ios_valid(conn,arg))return 0;
    if(!err->status){
        ios_range r={svc->start_handle,svc->end_handle};
        if(!ble_uuid_cmp(&svc->uuid.u,&ios_service.u))ios.svc=r;
        if(ble_uuid_u16(&svc->uuid.u)==0x1801)ios.gatt=r;
    }else if(err->status==BLE_HS_EDONE)ios_advance(FIND_GATT);
    else ios_retry();
    return 0;
}
static int ios_characteristics(uint16_t conn,const struct ble_gatt_error *err,
                               const struct ble_gatt_chr *chr,void *arg){
    if(!ios_valid(conn,arg))return 0;
    bool generic=ios.op==FIND_GATT;
    if(!err->status){
        // A CCCD may be separated from the value by other descriptors.
        ios_channel *all[]={&ios.changed,&ios.ds,&ios.ns};
        for(int i=generic?0:1;i<(generic?1:3);i++){
            ios_channel *c=all[i];
            if(c->val && chr->def_handle>c->val && chr->def_handle<=c->last)
                c->last=chr->def_handle-1;
        }
        ios_channel c={chr->val_handle,generic?ios.gatt.hi:ios.svc.hi,0};
        if(generic){
            if(ble_uuid_u16(&chr->uuid.u)==0x2a05)ios.changed=c;
        }else if(!ble_uuid_cmp(&chr->uuid.u,&ios_ns.u))ios.ns=c;
        else if(!ble_uuid_cmp(&chr->uuid.u,&ios_ds.u))ios.ds=c;
        else if(!ble_uuid_cmp(&chr->uuid.u,&ios_cp.u))ios.cp=c.val;
    }else if(err->status==BLE_HS_EDONE)ios_advance(generic?FIND_CHANGE:FIND_DATA);
    else ios_retry();
    return 0;
}
static ios_channel *ios_target(void){
    if(ios.op<=SUB_CHANGE)return &ios.changed;
    return ios.op<=SUB_DATA?&ios.ds:&ios.ns;
}
static int ios_descriptors(uint16_t conn,const struct ble_gatt_error *err,uint16_t handle,
                           const struct ble_gatt_dsc *dsc,void *arg){
    if(!ios_valid(conn,arg))return 0;
    if(!err->status){
        if(ble_uuid_u16(&dsc->uuid.u)==0x2902)ios_target()->ccc=dsc->handle;
    }else if(err->status==BLE_HS_EDONE)ios_advance(ios.op+1);
    else ios_retry();
    return 0;
}
static void ios_finish(void){
    if(!ios.ack || !ios.complete)return;
    ios_message *m=&ios.stream.msg;
    if(!ios.cancelled && !ios.changed_detail && m->dismiss){
        if(!++ios_serial)++ios_serial;
        m->token=ios_serial;
        unsigned i=ios.cursor++%32;
        ios.grants[i].uid=m->e.uid;
        ios.grants[i].token=m->token;
        ios.grants[i].sent=false;
        atomic_fetch_add(&ios_allowed,1);
    }
    if(!ios.cancelled)ios_emit(m);
    if(ios.op==RETRY)return;
    memset(&ios.stream,0,sizeof ios.stream);
    ios.op=LISTEN;ios.until=0;
    ios_next();
}
static int ios_written(uint16_t conn,const struct ble_gatt_error *err,
                       struct ble_gatt_attr *attr,void *arg){
    if(!ios_valid(conn,arg))return 0;
    if(ios.op==DISMISS){
        atomic_fetch_add(err->status?&ios_failed:&ios_acked,1);
        ios.op=LISTEN;ios.until=0;ios_next();
    }else if(ios.op==DETAIL){
        // A notification already removed from iOS can return Invalid UID.
        if(err->status==BLE_HS_ATT_ERR(0xa2)){
            ios.cancelled=ios.complete=true;
        }else if(err->status){ios_retry();return 0;}
        ios.ack=true;
        ios_finish();
    }else if(err->status && ios.op!=SUB_CHANGE)ios_retry();
    else ios_advance(ios.op+1);
    return 0;
}
static void ios_advance(unsigned op){
    int rc=0;
    ios.op=op;
    ios.until=mono_ms()+30000;
    void *ctx=(void *)(uintptr_t)++ios_cookie;
    switch(op){
    case FIND_SVC:
        ios_phase_set(IOS_DISCOVER);
        rc=ble_gattc_disc_all_svcs(ios.conn,ios_services,ctx);
        break;
    case FIND_GATT:case FIND_CHARS:{
        ios_range r=op==FIND_GATT?ios.gatt:ios.svc;
        if(!r.lo){
            if(op==FIND_GATT)ios_advance(FIND_CHARS);
            else ios_retry();
            return;
        }
        rc=ble_gattc_disc_all_chrs(ios.conn,r.lo,r.hi,ios_characteristics,ctx);
        break;
    }
    case FIND_CHANGE:case FIND_DATA:case FIND_SOURCE:{
        ios_channel *c=ios_target();
        if(!c->val || c->val>=c->last || (op==FIND_DATA && !ios.cp)){
            if(op==FIND_SOURCE)ios_retry();
            else ios_advance(op+2);
            return;
        }
        rc=ble_gattc_disc_all_dscs(ios.conn,c->val,c->last,ios_descriptors,ctx);
        break;
    }
    case SUB_CHANGE:case SUB_DATA:case SUB_SOURCE:{
        uint16_t ccc=ios_target()->ccc;
        if(!ccc){
            if(op==SUB_SOURCE)ios_retry();
            else ios_advance(op+1);
            return;
        }
        uint8_t enable[]={op==SUB_CHANGE?2:1,0};
        rc=ble_gattc_write_flat(ios.conn,ccc,enable,2,ios_written,ctx);
        break;
    }
    case LISTEN:
        ios_has_bond();
        ios.until=0;ios.backoff=0;ios_phase_set(IOS_SYNC);ios_next();return;
    default:return;
    }
    if(rc)ios_retry();
}
static void ios_next(void){
    uint32_t token;
    while(ios.op==LISTEN && ios.secure && xQueueReceive(ios_actions,&token,0)==pdTRUE){
        unsigned i=0;
        while(i<32 && (ios.grants[i].token!=token || ios.grants[i].sent))i++;
        if(i==32){atomic_fetch_add(&ios_failed,1);continue;}
        uint32_t uid=ios.grants[i].uid;
        uint8_t action[]={2,uid,uid>>8,uid>>16,uid>>24,1};
        ios.grants[i].sent=true;
        ios.op=DISMISS;ios.until=mono_ms()+5000;
        if(!ble_gattc_write_flat(ios.conn,ios.cp,action,sizeof action,ios_written,
                (void *)(uintptr_t)++ios_cookie))return;
        ios.grants[i].token=0;
        atomic_fetch_add(&ios_failed,1);
        ios.op=LISTEN;ios.until=0;
    }
    while(ios.n && ios.op==LISTEN){
        ios_event e=ios.pending[0];
        --ios.n;
        memmove(ios.pending,ios.pending+1,ios.n*sizeof e);
        if(!ios.cp || !ios.ds.ccc){
            ios_message msg={.e=e};
            ios_emit(&msg);
            continue;
        }
        uint8_t cmd[13];
        size_t len=ios_request(&ios.stream,e,cmd);
        ios.changed_detail=false;
        ios.ack=ios.complete=ios.cancelled=false;
        ios.op=DETAIL;ios.until=mono_ms()+8000;
        if(ble_gattc_write_flat(ios.conn,ios.cp,cmd,len,ios_written,
                (void *)(uintptr_t)++ios_cookie))ios_retry();
    }
}
static void ios_source(ios_event e){
    if(ios.op==DETAIL && ios.stream.msg.e.uid==e.uid)ios.changed_detail=true;
    for(unsigned i=0;i<32;i++)if(ios.grants[i].token && ios.grants[i].uid==e.uid){
        if(e.action==PHONE_REMOVE && ios.grants[i].sent)atomic_fetch_add(&ios_matched,1);
        ios.grants[i].token=0;
    }
    // A removal cancels even a partially received response. Drain it before
    // requesting the next UID so delayed fragments cannot get reassigned.
    if(e.action==PHONE_REMOVE){
        if(ios.op==DETAIL && ios.stream.msg.e.uid==e.uid)ios.cancelled=true;
        for(unsigned i=0;i<ios.n;){
            if(ios.pending[i].uid!=e.uid){i++;continue;}
            --ios.n;
            memmove(ios.pending+i,ios.pending+i+1,(ios.n-i)*sizeof e);
        }
        ios_message msg={.e=e};
        ios_emit(&msg);
        return;
    }
    for(unsigned i=0;i<ios.n;i++)if(ios.pending[i].uid==e.uid){
        if(ios.pending[i].action==PHONE_ADD)e.action=PHONE_ADD;
        ios.pending[i]=e;
        return;
    }
    if(ios.n==IOS_QUEUE){
        atomic_fetch_add(&ios_drops,1);
        if(e.flags&4)return;
        unsigned k=0;
        while(k<ios.n && !(ios.pending[k].flags&4))k++;
        if(k==ios.n)k=0;
        --ios.n;
        memmove(ios.pending+k,ios.pending+k+1,(ios.n-k)*sizeof e);
    }
    ios.pending[ios.n++]=e;
    ios_next();
}
static void ios_packet(uint16_t handle,struct os_mbuf *om){
    if(!ios.secure)return;
    if(handle==ios.changed.val){ios_retry();return;}
    if(ios.op!=SUB_SOURCE && ios.op!=LISTEN && ios.op!=DETAIL && ios.op!=DISMISS)return;
    uint8_t buf[512];
    unsigned len=OS_MBUF_PKTLEN(om);
    if(len>sizeof buf || os_mbuf_copydata(om,0,len,buf)){ios_retry();return;}
    if(handle==ios.ns.val){
        ios_event e;
        if(ios_decode(buf,len,&e))ios_source(e);
    }else if(handle==ios.ds.val && ios.op==DETAIL){
        int r=ios_fragment(&ios.stream,buf,len);
        if(r<0)ios_retry();
        else if(r){ios.complete=true;ios_finish();}
    }
}

static bool ios_has_bond(void){
    ble_addr_t peers[CONFIG_BT_NIMBLE_MAX_BONDS];
    int count=0;
    int rc=ble_store_util_bonded_peers(peers,&count,CONFIG_BT_NIMBLE_MAX_BONDS);
    // If the store cannot be read, do not replace an existing pairing.
    bool exists=rc || count;
    atomic_store(&ios_bonded,exists);
    return exists;
}
static void ios_pump(struct ble_npl_event *ev){
    if(atomic_exchange(&ios_forget,false)){
        ble_addr_t peers[CONFIG_BT_NIMBLE_MAX_BONDS];
        int count=0;
        if(ios.conn!=BLE_HS_CONN_HANDLE_NONE)
            ble_gap_terminate(ios.conn,BLE_ERR_REM_USER_CONN_TERM);
        ios_clear();
        if(!ble_store_util_bonded_peers(peers,&count,CONFIG_BT_NIMBLE_MAX_BONDS)){
            for(int i=0;i<count;i++)ble_gap_unpair(&peers[i]);
        }
        ios_has_bond();
        return;
    }
    if(ios.op==LISTEN)ios_next();
    if(!ios.until || mono_ms()<ios.until)return;
    if(!ios.secure){
        ios.until=0;
        atomic_store(&ios_pin,0);
        ble_gap_terminate(ios.conn,BLE_ERR_REM_USER_CONN_TERM);
    }else if(ios.op==RETRY)ios_advance(FIND_SVC);
    else ios_retry();
}
static int ios_gap(struct ble_gap_event *e){
    switch(e->type){
    case BLE_GAP_EVENT_CONNECT:
        ios_clear();
        if(!e->connect.status){
            ios.conn=e->connect.conn_handle;
            ios.until=mono_ms()+45000;
            ios_phase_set(IOS_AUTH);
            int rc=ble_gap_security_initiate(ios.conn);
            if(rc && rc!=BLE_HS_EALREADY)ble_gap_terminate(ios.conn,BLE_ERR_REM_USER_CONN_TERM);
        }
        break;
    case BLE_GAP_EVENT_PASSKEY_ACTION:{
        if(e->passkey.conn_handle!=ios.conn || e->passkey.params.action!=BLE_SM_IOACT_DISP ||
           ios_has_bond()){
            ble_gap_terminate(e->passkey.conn_handle,BLE_ERR_REM_USER_CONN_TERM);
            break;
        }
        struct ble_sm_io io={.action=BLE_SM_IOACT_DISP};
        io.passkey=esp_random()%1000000;
        atomic_store(&ios_pin,io.passkey+1);
        ios_phase_set(IOS_PAIR);
        if(ble_sm_inject_io(ios.conn,&io))ble_gap_terminate(ios.conn,BLE_ERR_REM_USER_CONN_TERM);
        break;
    }
    case BLE_GAP_EVENT_REPEAT_PAIRING:
        // Never silently delete the trusted phone on a new pairing request.
        ios_phase_set(IOS_REPAIR);
        return BLE_GAP_REPEAT_PAIRING_IGNORE;
    case BLE_GAP_EVENT_ENC_CHANGE:{
        struct ble_gap_conn_desc desc;
        if(e->enc_change.conn_handle!=ios.conn)break;
        atomic_store(&ios_pin,0);
        if(e->enc_change.status || ble_gap_conn_find(ios.conn,&desc) ||
           !desc.sec_state.encrypted || !desc.sec_state.authenticated){
            ble_gap_terminate(ios.conn,BLE_ERR_REM_USER_CONN_TERM);
            ios_clear();
            ios_phase_set(IOS_REPAIR);
        }else if(!ios.secure){
            ios.secure=true;
            ios_has_bond();
            ios_advance(FIND_SVC);
        }
        break;
    }
    case BLE_GAP_EVENT_NOTIFY_RX:
        if(e->notify_rx.conn_handle==ios.conn)
            ios_packet(e->notify_rx.attr_handle,e->notify_rx.om);
        break;
    case BLE_GAP_EVENT_DISCONNECT:
        atomic_fetch_add(&ios_lost,1);
        atomic_store(&ios_last_reason,e->disconnect.reason);
        ios_clear();ios_has_bond();
        break;
    }
    return 0;
}

static const char *ios_source_name(const ios_message *m){
    static const struct {const char *bundle,*name;} apps[]={
        {"com.tencent.xin","微信"},{"com.tencent.mqq","QQ"},
        {"com.apple.MobileSMS","信息"},{"com.apple.mobilephone","电话"},
        {"com.apple.mobilemail","邮件"},{"com.apple.mobilecal","日历"},
        {"net.whatsapp.WhatsApp","WhatsApp"},{"ph.telegra.Telegraph","Telegram"}
    };
    for(unsigned i=0;i<sizeof apps/sizeof apps[0];i++)
        if(!strcmp(m->app,apps[i].bundle))return apps[i].name;
    static const char *const category[]={"iPhone","来电","未接来电","语音信箱","消息",
        "日历","电子邮件","新闻","健康","商务","位置","娱乐"};
    return category[m->e.category];
}
void ios_attention(void);
// Called only with the LVGL lock. Disconnect purges old sessions even if the
// same connection handle was immediately reused by the controller.
static void ios_present(bool enabled,wireless_state *state){
    static unsigned epoch;
    static uint64_t sequence;
    unsigned now=atomic_load(&ios_epoch);
    state->ios=atomic_load(&ios_status);
    state->pin=atomic_load(&ios_pin);
    state->bonded=atomic_load(&ios_bonded);
    bool active=enabled && state->ios==IOS_SYNC && atomic_load(&phone_connected);
    if(!active || epoch!=now){
        notices_connect(false);
        epoch=now;
    }
    if(active)notices_connect(true);
    if(!ios_out)return;
    ios_message m;
    while(xQueueReceive(ios_out,&m,0)==pdTRUE){
        if(!active || m.session!=now || now!=atomic_load(&ios_epoch))continue;
        phone_event event={.session=phone_session(),.uid=m.e.uid,.sequence=++sequence,.dismiss_token=m.token,
            .action=(phone_action)m.e.action,.flags=m.e.flags,.category=m.e.category,
            .category_count=m.e.count,.title=m.title,.body=m.body,.source=ios_source_name(&m)};
        if(phone_receive(&event)){
            if(m.e.action==PHONE_REMOVE)atomic_fetch_add(&ios_removed,1);
            atomic_fetch_add(&ios_delivered,1);
            if(m.e.action==PHONE_ADD && !(m.e.flags&4) && watch_asleep())
                atomic_fetch_add(&ios_sleep_rx,1);
            if(m.e.action==PHONE_ADD && !(m.e.flags&5))ios_attention();
        }
    }
}
