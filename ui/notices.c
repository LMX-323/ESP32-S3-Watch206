#include "internal.h"
#include "notices.h"

enum { STORE_NOTIFICATION_POLICY=26 };
static notification_prefs policies=NOTIFICATION_DEFAULT;
void notices_policy_init(void){
    const notification_prefs defaults=NOTIFICATION_DEFAULT;
    notification_prefs p;
    policies=defaults;
    if(svc_read(STORE_NOTIFICATION_POLICY,&p,sizeof p)==sizeof p && notification_valid(&p))policies=p;
}
notification_mode notices_mode(notification_group group){
    return (unsigned)group<NOTIFY_GROUPS?(notification_mode)policies.mode[group]:NOTIFY_QUIET;
}
bool notices_mode_set(notification_group group,notification_mode mode){
    if((unsigned)group>=NOTIFY_GROUPS || (unsigned)mode>=NOTIFY_MODES)return false;
    notification_prefs p=policies;
    p.mode[group]=mode;
    if(!svc_write(STORE_NOTIFICATION_POLICY,&p,sizeof p))return false;
    policies=p;
    return true;
}
static notification_mode event_mode(const phone_event *e){
#ifdef WATCH206_IOS
    return notices_mode(notification_class(e->app,e->category));
#else
    (void)e;return NOTIFY_ACTIVE;
#endif
}
bool phone_attention_allowed(const phone_event *e){
    return e && notification_attention(event_mode(e),e->action,e->flags);
}

static notice items[NOTICE_LIMIT];
static unsigned count,serial;
// Changes only on accepted, newly inserted unread records, even off screen.
static unsigned last_arrival;
unsigned notice_arrival(void){return last_arrival;}
static bool locked;
static uint32_t session,generation;
// Recent UIDs include tombstones. When recycled, fail closed for older events.
static struct {uint32_t uid;uint64_t seq;} recent[32];
static uint64_t floor_seq;
uint32_t phone_session(void){return session;}
bool notice_locked(void){return locked;}
void notice_lock(bool value){
    if(value==locked)return;
    locked=value;
    shell_notices_changed(true);
}
unsigned system_count(void){return count;}
unsigned system_unread(void){
    unsigned n=0;
    for(unsigned i=0;i<count;i++)n+=!items[i].read;
    return n;
}
const notice *notice_at(unsigned i){return i<count?items+i:NULL;}
notice *notices_find(unsigned id){
    for(unsigned i=0;i<count;i++)if(items[i].id==id)return items+i;
    return NULL;
}
void notices_delete(unsigned id){
    notice *n=notices_find(id);
    if(!n)return;
    --count;
    memmove(n,n+1,(items+count-n)*sizeof *n);
    memset(items+count,0,sizeof *items);
}
void notices_connect(bool enabled){
    if(enabled==!!session)return;
    if(enabled){
        if(!++generation)++generation;
        session=generation;
    }else{
        session=0;
        memset(recent,0,sizeof recent);
        floor_seq=0;
        for(unsigned i=count;i;i--)
            if(items[i-1].kind==NOTICE_PHONE)notices_delete(items[i-1].id);
        shell_notices_changed(true);
    }
}
static notice *add(unsigned kind,unsigned age,bool read){
    if(count<NOTICE_LIMIT)++count;
    memmove(items+1,items,(count-1)*sizeof *items);
    unsigned stamp=(data.hour*60+data.minute+1440-age)%1440;
    if(!++serial)++serial;
    if(!read)last_arrival=serial;
    items[0]=(notice){.id=serial,.kind=kind,.h=stamp/60,.m=stamp%60,.read=read,.attention=!read};
    return items;
}
void notices_local(unsigned kind,unsigned age,bool read){
    if(kind>NOTICE_BREAK || kind==NOTICE_PHONE)return;
    notice *n=add(kind,age,read);
#ifdef WATCH206_IOS
    // Local timers, alarms and focus transitions remain independent.
    n->attention=!read && (kind==NOTICE_TIMER || kind==NOTICE_ALARM ||
                          kind==NOTICE_FOCUS || kind==NOTICE_BREAK);
#else
    (void)n;
#endif
}
void shell_notify(unsigned kind){
    if(kind>NOTICE_BREAK || kind==NOTICE_PHONE)return;
    notices_local(kind,0,false);
    shell_notices_changed(false);
}
// Decode bounded, NUL-terminated attributes, preserving full UTF-8 units.
#ifdef WATCH206_IOS
LV_FONT_DECLARE(wrist_21)
#define PHONE_FONT (&wrist_21)
#else
#define PHONE_FONT UI_BODY
#endif
static void copy_text(char *dst,size_t cap,const char *src,bool lines){
    size_t used=0;
    const unsigned char *s=(const unsigned char *)src;
    while(*s && used+1<cap){
        unsigned a=*s,len=a<128?1:a>=194&&a<=223?2:a>=224&&a<=239?3:a>=240&&a<=244?4:0;
        unsigned cp=len==1?a:a&(127u>>len);
        for(unsigned j=1;j<len;j++){
            if((s[j]&192)!=128){len=0;break;}
            cp=(cp<<6)|(s[j]&63);
        }
        lv_font_glyph_dsc_t g={0};
        if(lines && a==10)dst[used++]='\n';
        else if(!len || cp<32 || (len==3&&cp<2048) || (len==4&&cp<65536) ||
                (cp>=0xd800&&cp<=0xdfff) || cp>0x10ffff ||
                !lv_font_get_glyph_dsc(PHONE_FONT,&g,cp,0) || g.is_placeholder)
            dst[used++]='?';
        else{
            if(used+len>=cap)break;
            memcpy(dst+used,s,len);used+=len;
        }
        s+=len?len:1;
    }
    memset(dst+used,0,cap-used);
}
bool phone_receive(const phone_event *e){
    if(!session || !e || session!=e->session || e->sequence<=floor_seq ||
       (unsigned)e->action>PHONE_REMOVE || e->category>11)return false;
    unsigned slot=0;
    bool seen=false;
    for(unsigned i=0;i<sizeof recent/sizeof *recent;i++){
        if(recent[i].seq && recent[i].uid==e->uid){
            if(e->sequence<=recent[i].seq)return false;
            seen=true;slot=i;break;
        }
        if(recent[i].seq<recent[slot].seq)slot=i;
    }
    notice *n=NULL;
    for(unsigned i=0;i<count;i++)
        if(items[i].kind==NOTICE_PHONE && items[i].uid==e->uid)n=items+i;
    // Replaced, removed and dismissed UIDs stay retired in the replay window.
    if((n || seen) && e->action==PHONE_ADD)return false;
    if(recent[slot].uid!=e->uid && recent[slot].seq){
        if(e->sequence<=recent[slot].seq)return false;
        floor_seq=recent[slot].seq;
    }
    recent[slot].seq=e->sequence;
    recent[slot].uid=e->uid;
    bool discard=e->action==PHONE_REMOVE || event_mode(e)==NOTIFY_OFF;
#ifndef WATCH206_IOS
    discard|=e->category!=4 && e->category!=5;
#endif
    if(discard){
        if(n)notices_delete(n->id);
        if(n || e->action==PHONE_REMOVE)shell_notices_changed(true);
        return n!=NULL;
    }
    if(!n){
        if(e->action!=PHONE_ADD)return false;
        if(e->group)for(unsigned i=0;i<count;i++){
            if(items[i].kind!=NOTICE_PHONE || items[i].group!=e->group)continue;
            if(items[i].sequence>=e->sequence)return false;
            notices_delete(items[i].id);
            break;
        }
        bool historical=false;
#ifdef WATCH206_IOS
        historical=(e->flags&4)!=0; // Existing items are synced without new attention.
#endif
        n=add(NOTICE_PHONE,0,historical);
        n->attention=phone_attention_allowed(e);
        n->uid=e->uid;n->group=e->group;
    }
    n->sequence=e->sequence;
    n->dismiss_token=e->dismiss_token;
    n->scheduled=e->category==5;
    if(e->source)copy_text(n->source,sizeof n->source,e->source,false);
    if(e->sender)copy_text(n->sender,sizeof n->sender,e->sender,false);
    if(e->title || e->action==PHONE_ADD)
        copy_text(n->title,sizeof n->title,e->title&&*e->title?e->title:"消息",false);
    if(e->body || e->action==PHONE_ADD)
        copy_text(n->body,sizeof n->body,e->body?e->body:"",true);
    shell_notices_changed(e->action==PHONE_MODIFY || e->group!=0);
#if defined(WATCH206_IOS) && defined(WATCH206_WIRELESS)
    /* Every ingress, including the simulator, follows the same wake path. */
    if(phone_attention_allowed(e)){
        extern void ios_attention(void);
        ios_attention();
    }
#endif
    return true;
}
