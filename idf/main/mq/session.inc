// Lab task only. No network call under the UI lock. The generation travels
// with each queue entry and changes on disconnect, stop or transport switch.
static struct {
    unsigned epoch,serial;
    mq_packet pending;
    int64_t latest[3],expiry[3];
    int temp,sky,code,pct;
    struct {char id[33];int64_t until;} seen[16];
    bool sleep;
} mq_session;
static bool mq_send(const mq_packet *p,const mq_command *r,const char *status,int64_t now){
    int mode=atomic_load(&mq_mode);
    if(mode==MQ_BLE && p->route!=MQ_MESSAGE)return true;
    mq_frame f={.route=p->route,.epoch=mq_session.epoch,.deadline=p->until};
    if(f.epoch!=atomic_load(&mq_epoch) || !mq_response(&f,p,r,status,now))return false;
    if(mode==MQ_BLE){
        if(!atomic_load(&mq_ccc) || f.len>atomic_load(&mq_mtu)-3)return false;
        return xQueueSend(mq_out,&f,0)==pdTRUE;
    }
    if(mode!=MQ_WIFI || !atomic_load(&mq_online) || !mq_wifi_out ||
       xQueueSend(mq_wifi_out,&f,0)!=pdTRUE)return false;
    xTaskNotifyGive(mq_task);return true;
}
static bool mq_remember(const mq_packet *p,int64_t now){
    int free_slot=-1;
    for(int i=0;i<16;i++){
        if(mq_session.seen[i].until<=now)free_slot=i;
        else if(!strcmp(mq_session.seen[i].id,p->id))return false;
    }
    if(free_slot<0)return false;
    strcpy(mq_session.seen[free_slot].id,p->id);
    mq_session.seen[free_slot].until=p->ts+60;
    return true;
}
static bool mq_apply(const mq_frame *f,int64_t now){
    if(f->epoch!=mq_session.epoch || f->epoch!=atomic_load(&mq_epoch))return false;
    if(!f->len && (f->route==MQ_WEATHER || f->route==MQ_CODEX)){
        mq_session.expiry[f->route]=0;return true;
    }
    mq_packet p;
    if(!mq_decode(f,now,&p))return false;
    int k=p.route;
    if(k==MQ_MESSAGE){
        if(!mq_remember(&p,now))return false;
        if(mq_session.pending.prompt.kind)return mq_send(&p,NULL,"busy",now);
        if(!++mq_session.serial)++mq_session.serial;
        p.prompt.token=mq_session.serial;
        mq_session.pending=p;
        return true;
    }
    if(p.ts<=mq_session.latest[k])return false;
    mq_session.latest[k]=p.ts;mq_session.expiry[k]=p.until;
    if(k==MQ_WEATHER){mq_session.temp=p.temp;mq_session.sky=p.sky;}
    else{mq_session.code=p.code;mq_session.pct=p.pct;}
    return mq_send(&p,NULL,"ok",now);
}
static bool mq_answer(const mq_command *r,int64_t now){
    mq_packet *p=&mq_session.pending;
    if(!r->token || p->prompt.token!=r->token || p->until<=now || !now ||
        mq_session.epoch!=atomic_load(&mq_epoch))return false;
    bool ok=false;
    if(r->index==-1)ok=mq_send(p,NULL,"rejected",now);
    else if(p->prompt.kind==MQ_NOTIFY && r->index==0)ok=mq_send(p,NULL,"shown",now);
    else if(p->prompt.kind==MQ_CHOICE || p->prompt.kind==MQ_TEXT)ok=mq_send(p,r,"answered",now);
#if MQ_ALLOW_SLEEP
    else if(p->prompt.kind==MQ_SLEEP && r->index==0){
        mq_session.sleep=true;ok=true;
    }
#endif
    if(ok || r->index==-1)*p=(mq_packet){0};
    return ok;
}
static void mq_poll(const wireless_request *r,wireless_state *s,bool independent){
    int mode=atomic_load(&mq_mode);
    if(r->mq.change && r->mq.mode>=MQ_OFF && r->mq.mode<=MQ_WIFI)mode=r->mq.mode;
    if(mode==MQ_BLE && (!r->bluetooth || r->forget))mode=MQ_OFF;
    if(mode==MQ_WIFI && (s->wifi==NET_OFF || s->wifi==NET_AP))mode=MQ_OFF;
    if(mode && !mq_in)mq_in=xQueueCreate(5,sizeof(mq_frame));
    if(mode==MQ_BLE && !mq_out)mq_out=xQueueCreate(3,sizeof(mq_frame));
    if(mode && (!mq_in || (mode==MQ_BLE && !mq_out))){mode=MQ_OFF;atomic_fetch_add(&mq_drop,1);}
    uint64_t ms=mono_ms();
    int64_t now=wall_ms()/1000;
    bool switching=atomic_load(&mq_mode)!=mode;
    if(switching){
        atomic_store(&mq_mode,MQ_OFF);
        atomic_fetch_add(&mq_epoch,1);
        atomic_store(&mq_reopen,false);
        mq_scan_until=mode==MQ_BLE?ms+60000:0;
        atomic_store(&mq_mode,mode);
    }
    if(mode==MQ_BLE && r->mq.scan){
        mq_scan_until=ms+60000;
        atomic_store(&mq_reopen,atomic_load(&phone_connected));
    }
    bool scan=mode==MQ_BLE && ms<mq_scan_until;
    if(switching || scan!=mq_scan_adv){
        mq_scan_adv=scan;
        if(phone_running && atomic_load(&phone_synced) && ble_gap_adv_active())ble_gap_adv_stop();
    }
    bool ip=s->wifi==NET_UP && independent;
    mq_direct(mode==MQ_WIFI && ip && mq_profile() && now);
    unsigned gen=atomic_load(&mq_epoch);
    if(mq_session.epoch!=gen || (!now && mq_session.pending.prompt.kind)){
        mq_session.epoch=gen;mq_session.pending=(mq_packet){0};mq_session.sleep=false;
        if(!mode || !now || r->mq.change)memset(mq_session.expiry,0,sizeof mq_session.expiry);
    }
    for(int k=1;k<=2;k++)if(!now || mq_session.expiry[k]<=now)mq_session.expiry[k]=0;
    if(mq_session.pending.until<=now && mq_session.pending.prompt.kind)mq_session.pending=(mq_packet){0};
    if(r->mq.token && !mq_answer(&r->mq,now))atomic_fetch_add(&mq_drop,1);
    mq_frame f;
    for(int i=0;mq_in && i<3 && xQueueReceive(mq_in,&f,0)==pdTRUE;i++){
        if(!mode || !now || !mq_apply(&f,now))atomic_fetch_add(&mq_drop,1);
        else s->mq.received++;
    }
    mq_view *v=&s->mq;
    v->mode=mode;v->mtu=mode==MQ_BLE?atomic_load(&mq_mtu):0;
    v->phase=!mode?MQ_DISABLED:!now?MQ_CLOCK:
        mode==MQ_BLE?(v->mtu && atomic_load(&mq_ccc)?MQ_SUB:
           (scan && !atomic_load(&phone_connected)?MQ_SCAN:MQ_WAIT)):
        !mq_profile()?MQ_NO_CFG:!ip?MQ_NOIP:atomic_load(&mq_online)?MQ_ONLINE:
        (atomic_load(&mq_attempt) || !mq_task)?MQ_RETRY:MQ_CONNECT;
    v->dropped=atomic_load(&mq_drop);v->sent=atomic_load(&mq_tx);
    v->prompt=mq_session.pending.prompt;
    v->code=mq_session.expiry[MQ_CODEX]>now?mq_session.code:-1;
    v->pct=v->code<0?-1:mq_session.pct;
}
static void mq_present(const wireless_state *s){
    mq_weather(mq_session.sky,mq_session.temp,mq_session.expiry[MQ_WEATHER]>(int64_t)(wall_ms()/1000));
    mq_codex(s->mq.code,s->mq.pct);
    if(mq_session.sleep){
        mq_session.sleep=false;
        if(mq_session.epoch==atomic_load(&mq_epoch))watch_sleep(true);
    }
}
