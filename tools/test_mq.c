#include <assert.h>
#include <stdatomic.h>
#include <stdlib.h>
#define WATCH206_IOS 1
#define WATCH206_MQTT 1
#include "wireless.h"
#include "mq/protocol.h"
typedef struct {mq_frame f[6];int count;} queue;
static queue queues[3];
static queue *mq_in=queues,*mq_out=queues+1,*mq_wifi_out=queues+2;
static atomic_uint mq_epoch,mq_tx,mq_drop,mq_attempt;
static atomic_int mq_mode,mq_mtu;
static atomic_bool mq_ccc,mq_reopen,mq_online,phone_synced,phone_connected;
static bool phone_running,mq_scan_adv,mq_task=true;
static uint64_t mq_scan_until,tick=1,utc=1800000000;
static int sleep_calls;
#define pdTRUE 1
#define xQueueCreate(a,b) NULL
#define xTaskNotifyGive(t) ((void)0)
#define mono_ms() tick
#define wall_ms() (utc*1000)
#define ble_gap_adv_active() 0
#define ble_gap_adv_stop() ((void)0)
#define mq_direct(enable) (mq_online=(enable))
#define mq_profile() true
#define watch_sleep(b) (sleep_calls++)
#define mq_weather(a,b,c) ((void)0)
#define mq_codex(a,b) ((void)0)
static int xQueueSend(queue *q,const mq_frame *p,int t){
    if(q->count>=6)return 0;
    q->f[q->count++]=*p;return 1;
}
static int xQueueReceive(queue *q,mq_frame *p,int t){
    if(!q->count)return 0;
    *p=q->f[0];memmove(q->f,q->f+1,(--q->count)*sizeof *p);return 1;
}
#include "mq/session.inc"
static wireless_state s={.wifi=NET_UP};
static wireless_request r={.bluetooth=true};
static void poll_lab(void){
    mq_poll(&r,&s,true);mq_present(&s);r.mq=(mq_command){0};
}
static void mode(int m){
    r.mq.change=true;r.mq.mode=m;poll_lab();
    mq_ccc=true;mq_mtu=185;
}
static mq_frame frame(const char *raw){
    mq_frame f={.epoch=mq_epoch,.len=(int)strlen(raw)};
    assert(f.len<=MQ_MAX);strcpy(f.data,raw);return f;
}
static bool accept(const char *raw){
    mq_frame f=frame(raw);mq_packet p;return mq_decode(&f,utc,&p);
}
#define START "{\"v\":1,\"id\":\"x\",\"ts\":1800000000,\"ttl\":45,"
#define TAIL "\"name\":\"ask_text\",\"arguments\":{\"message\":\"Hello\"}}"
static void tests(void){
    assert(accept(START TAIL));
    assert(!accept(START "\"id\":\"z\"," TAIL));
    assert(!accept(START "\"extra\":true," TAIL));
    assert(!accept(START "\"name\":\"run\",\"arguments\":{}}"));
    assert(!accept(START "\"name\":\"ask_text\",\"arguments\":{\"message\":\"A\\u0000B\"}}"));
    assert(!accept(START "\"name\":\"ask_text\",\"arguments\":{\"message\":\"\xc0\x80\"}}"));
    assert(!accept(START "\"name\":\"ask_choice\",\"arguments\":{\"message\":\"?\",\"buttons\":[\"A\",\"A\"]}}"));
    assert(!accept(START "\"name\":\"ask_text\",\"arguments\":{\"message\":\"a\",\"approval\":true}}"));
    assert(!accept(START "\"name\":\"ask_text\",\"arguments\":{\"message\":\"a\",\"timeout_seconds\":45.0}}"));
    assert(!accept(START "\"celsius\":-91,\"sky\":1}"));
    assert(!accept(START "\"state\":\"idle\",\"remainingPct\":101}"));
    assert(!accept(START "\"state\":\"idle\",\"remainingPct\":01}"));
    assert(!accept(START "\"state\":\"idle\",\"remainingPct\":-1}"));
    assert(!accept(START TAIL "{}"));
    assert(!accept(START "\"z\":[[[[[[[1]]]]]]]}"));
    utc=0;assert(!accept(START TAIL));utc=1799999994;assert(!accept(START TAIL));
    utc=1800000045;assert(!accept(START TAIL));utc=1800000000;
    assert(!mq_topic(MQ_ROOT "down/#",strlen(MQ_ROOT "down/#")));
    mq_stream stream={0};
    assert(mq_fragment(&stream,"{",1,20)==0);
    assert(mq_fragment(&stream,"}",1,3020)<0);
    assert(mq_fragment(&stream,"{}",513,4000)<0);
    mq_frame f={0};int total;
    assert(mq_chunk(&f,&total,3,true,0,2,"{}",2)<0);
    assert(mq_chunk(&f,&total,1,false,0,2,"{",1)==0);
    assert(mq_chunk(&f,&total,0,false,2,2,"}",1)<0);
    assert(mq_chunk(&f,&total,0,false,0,2,"{}",2)<0);
    assert(mq_chunk(&f,&total,1,true,0,513,"{}",2)<0);
    assert(mq_chunk(&f,&total,1,true,0,0,NULL,0)==1);
    mode(MQ_BLE);assert(mq_scan_adv);tick+=60000;poll_lab();assert(!mq_scan_adv);
    f=frame(START TAIL);assert(mq_apply(&f,utc) && !mq_apply(&f,utc));poll_lab();
    unsigned token=s.mq.prompt.token;assert(token && !mq_out->count);
    r.mq=(mq_command){.token=token,.text="Hi"};mq_mtu=23;poll_lab();
    assert(!mq_out->count && s.mq.prompt.token==token);
    mq_epoch++;r.mq=(mq_command){.token=token,.text="Hi"};poll_lab();
    assert(!mq_out->count && !s.mq.prompt.token && !mq_apply(&f,utc));
    mode(MQ_WIFI);
    f=frame(START "\"celsius\":-5,\"sky\":3}");f.route=MQ_CODEX;assert(!mq_apply(&f,utc));
    f.route=MQ_WEATHER;assert(mq_apply(&f,utc) && !mq_apply(&f,utc));
    assert(mq_session.expiry[1] && mq_session.temp==-5);
    f.len=0;assert(mq_apply(&f,utc) && !mq_session.expiry[1]);
    f=frame(START "\"state\":\"done\",\"remainingPct\":32}");assert(mq_apply(&f,utc));
    poll_lab();assert(s.mq.code==4 && s.mq.pct==32);
    utc+=45;poll_lab();assert(s.mq.code==-1);
    utc=1800000000;
    const char *sleep="{\"v\":1,\"ts\":1800000000,\"ttl\":10,\"id\":\"sleep\",\"name\":\"watch_sleep\",\"arguments\":{}}";
#if MQ_ALLOW_SLEEP
    f=frame(sleep);assert(mq_apply(&f,utc));poll_lab();assert(!sleep_calls);
    r.mq.token=s.mq.prompt.token;poll_lab();assert(sleep_calls==1);poll_lab();assert(sleep_calls==1);
#else
    assert(!accept(sleep) && !sleep_calls);
#endif
    mode(MQ_OFF);assert(!s.mq.prompt.token && !mq_online);
    puts("PASS strict JSON, topic, TTL, fragments, session, reconnect, replay, MTU, sleep opt-in");
}
int main(int argc,char **argv){
    if(argc==1){tests();return 0;}
    int ble=!strcmp(argv[1],"ble");
    mode(ble?MQ_BLE:MQ_WIFI);
    char buf[600];
    while(fgets(buf,sizeof buf,stdin)){
        char *body=strchr(buf,' ');assert(body);*body++=0;
        int route=mq_topic(buf,strlen(buf));assert(route);
        int n=strcspn(body,"\r\n");body[n]=0;
        mq_stream st={0};int total=0;
        for(int i=0;i<n;){
            int size=n-i>17?17:n-i;
            int rc=ble?mq_fragment(&st,body+i,size,10+i):
                mq_chunk(&st.frame,&total,i?0:route,route!=3,i,n,body+i,size);
            i+=size;assert(rc==(i==n));
        }
        st.frame.epoch=mq_epoch;assert(xQueueSend(mq_in,&st.frame,0));poll_lab();
        assert(!s.mq.dropped);
        if(route==MQ_MESSAGE){
            assert(s.mq.prompt.token);r.mq.token=s.mq.prompt.token;
            if(s.mq.prompt.kind==MQ_CHOICE)r.mq.index=1;
            if(s.mq.prompt.kind==MQ_TEXT)strcpy(r.mq.text,"收到 OK");
            poll_lab();assert(!s.mq.prompt.kind);
        }
        mq_frame reply;
        if(xQueueReceive(ble?mq_out:mq_wifi_out,&reply,0))
            printf("%s %s\n",reply.route==MQ_MESSAGE?"reply":"ack",reply.data);
        else{assert(ble && route!=MQ_MESSAGE);puts("snapshot");}
    }
    return 0;
}
