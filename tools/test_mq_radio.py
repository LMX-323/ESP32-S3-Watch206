"""Exercise the firmware callbacks with synthetic GAP/ATT and MQTT events."""
from pathlib import Path
import sys, subprocess
base=Path(__file__).resolve().parents[1]
deps=Path(sys.argv[1]).resolve()
p=base/'idf/main/mq'
ble=(p/'radio.inc').read_text(encoding='utf8')
mqtt=(p/'direct.inc').read_text(encoding='utf8')
def section(s,a,b):
    return s[s.index(a):s.index(b,s.index(a))]
src=r'''
#define main protocol_cli
#include "test_mq.c"
#undef main
struct os_mbuf {const char *data;int n;};
struct ble_gatt_access_ctxt {int op;struct os_mbuf *om;};
struct ble_gap_conn_desc {struct {int authenticated,encrypted,bonded,key_size;} sec_state;};
static struct ble_gap_conn_desc peer={{1,1,1,16}};
static struct {int conn,secure;} ios={7,1};
static atomic_bool ios_forget;
static int mq_tx_handle=8,sent,ancs,ended;
static mq_stream mq_ble_rx;
#define ble_gap_conn_find(c,d) (*(d)=peer,0)
#define OS_MBUF_PKTLEN(o) ((o)->n)
#define os_mbuf_copydata(o,a,n,b) (memcpy(b,(o)->data,n),0)
enum { BLE_GATT_ACCESS_OP_WRITE_CHR=1,BLE_ATT_ERR_READ_NOT_PERMITTED,
 BLE_ATT_ERR_INSUFFICIENT_AUTHEN,BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN,
 BLE_ATT_ERR_INSUFFICIENT_RES,BLE_ATT_ERR_INSUFFICIENT_AUTHOR,
 BLE_GAP_EVENT_CONNECT,BLE_GAP_EVENT_DISCONNECT,BLE_GAP_EVENT_SUBSCRIBE };
struct ble_gap_event {int type;struct {int attr_handle,conn_handle,cur_notify;} subscribe;};
struct ble_npl_event {int v;};
#define ios_pump(e) ancs++
#define ble_att_mtu(c) 185
#define BLE_HS_CONN_HANDLE_NONE 65535
#define ble_gap_terminate(c,r) ended++
static struct os_mbuf fixture;
#define ble_hs_mbuf_from_flat(p,n) (fixture=(struct os_mbuf){p,n},&fixture)
#define ble_gatts_notify_custom(c,h,o) (sent++,0)
''' + section(ble,'static void mq_unlink','static const struct ble_gatt_chr_def')+section(ble,'static void mq_gap','// During explicit')+r'''
typedef int esp_event_base_t;
typedef struct {
    int client,msg_id,topic_len,retain,current_data_offset,total_data_len,data_len;
    const char *topic,*data;
    struct {int error_type;} *error_handle;
} event,*esp_mqtt_event_handle_t;
enum {MQTT_EVENT_CONNECTED,MQTT_EVENT_SUBSCRIBED,MQTT_EVENT_DISCONNECTED,
      MQTT_EVENT_ERROR,MQTT_EVENT_DATA,MQTT_ERROR_TYPE_SUBSCRIBE_FAILED};
static atomic_bool mq_want_wifi,mq_fault;
static mq_frame mq_direct_rx;
static int mq_total,mq_sub_ids[3],mq_grants,subs;
static int esp_mqtt_client_subscribe(int c,const char *topic,int qos){
    assert(qos==1 && mq_topic(topic,strlen(topic))==subs+1);return ++subs;
}
''' + section(mqtt,'static void mq_event','static esp_mqtt_client_handle_t mq_start')+r'''
int main(void){
    mode(MQ_BLE);
    struct os_mbuf b={"GETCONFIG",9};
    struct ble_gatt_access_ctxt ctx={BLE_GATT_ACCESS_OP_WRITE_CHR,&b};
    assert(mq_access(6,0,&ctx,NULL)==BLE_ATT_ERR_INSUFFICIENT_AUTHEN);
    peer.sec_state.authenticated=0;assert(mq_access(7,0,&ctx,NULL));peer.sec_state.authenticated=1;
    peer.sec_state.bonded=0;assert(mq_access(7,0,&ctx,NULL));peer.sec_state.bonded=1;
    peer.sec_state.encrypted=0;assert(mq_access(7,0,&ctx,NULL));peer.sec_state.encrypted=1;
    assert(!mq_access(7,0,&ctx,NULL) && !mq_in->count && !mq_out->count);
    struct ble_gap_event e={BLE_GAP_EVENT_SUBSCRIBE,{8,7,1}};
    mq_gap(&e);mq_host_pump(NULL);assert(ancs==1 && mq_ccc && mq_mtu==185);
    const char *msg=START TAIL;
    for(int i=0;msg[i];i++){
        b=(struct os_mbuf){msg+i,1};assert(!mq_access(7,0,&ctx,NULL));
    }
    poll_lab();assert(s.mq.prompt.kind==MQ_TEXT);
    r.mq=(mq_command){.token=s.mq.prompt.token,.text="hello"};poll_lab();
    mq_host_pump(NULL);assert(sent==1 && ancs==2);
    mq_frame f=frame("old");f.deadline=utc+10;assert(xQueueSend(mq_out,&f,0));
    e.type=BLE_GAP_EVENT_DISCONNECT;mq_gap(&e);mq_host_pump(NULL);assert(!mq_ccc && sent==1);
    mq_reopen=true;mq_host_pump(NULL);assert(ended==1);
    mode(MQ_WIFI);mq_online=false;mq_want_wifi=true;
    assert(mq_access(7,0,&ctx,NULL));
    void *gen=(void*)(uintptr_t)mq_epoch;
    event v={0};
    mq_event(gen,0,MQTT_EVENT_CONNECTED,&v);assert(subs==3);
    for(v.msg_id=1;v.msg_id<=3;v.msg_id++){
        mq_event(gen,0,MQTT_EVENT_SUBSCRIBED,&v);assert(mq_online==(v.msg_id==3));
    }
    v.topic=mq_down[1];v.topic_len=strlen(v.topic);v.retain=1;
    const char *w=START "\"celsius\":8,\"sky\":2}";
    v.data=w;v.total_data_len=strlen(w);v.data_len=18;
    mq_event(gen,0,MQTT_EVENT_DATA,&v);assert(!mq_in->count);
    v.data+=18;v.topic=NULL;v.topic_len=0;
    v.data_len=v.total_data_len-18;v.current_data_offset=18;
    mq_event(gen,0,MQTT_EVENT_DATA,&v);poll_lab();
    assert(mq_session.temp==8 && mq_wifi_out->count==1);
    mq_event(gen,0,MQTT_EVENT_DISCONNECTED,&v);assert(!mq_online && mq_fault);
    mq_event(gen,0,MQTT_EVENT_CONNECTED,&v);assert(subs==3);
    puts("PASS real GAP + NUS access + ANCS pump dispatch + MQTT SUBACK/DATA/disconnect callbacks with fake drivers");
}
'''
out=base/'local'
(out/'mq-radio.c').write_text(src,encoding='utf8')
cj=deps/'esp-idf-v5.5.5/components/json/cJSON'
subprocess.run([deps/'llvm-mingw-20250613-ucrt-x86_64/bin/clang.exe','-std=c11','-Itools','-Iui','-Iidf/main','-I',cj,out/'mq-radio.c',cj/'cJSON.c','-o',out/'mq-radio.exe'],check=True,cwd=base)
subprocess.run([out/'mq-radio.exe'],check=True)
