#pragma once
#include "config.h"
#include "mq_view.h"
#include "cJSON.h"
#include <string.h>
#include <stdio.h>
#include <stdint.h>

typedef struct {
    unsigned epoch;
    int64_t deadline;
    int route,len;
    char data[MQ_MAX+1];
} mq_frame;

typedef struct {
    int route,sky,temp,code,pct;
    int64_t ts,until;
    char id[33];
    mq_prompt prompt;
} mq_packet;

// A write can end anywhere in a JSON string, including a multibyte codepoint.
// A single complete value must end within the same write as the closing brace.
typedef struct {
    mq_frame frame;
    uint64_t deadline;
    int depth;
    bool quote,escape;
} mq_stream;
static int mq_fragment(mq_stream *s,const char *bytes,int n,uint64_t ms){
    if(s->frame.len && ms>=s->deadline)*s=(mq_stream){0};
    int pos=s->frame.len;
    if(n<=0 || n>MQ_MAX-pos || (!pos && *bytes!='{'))return -1;
    if(!pos)s->deadline=ms+3000;
    for(int i=0;i<n;i++){
        unsigned char c=bytes[i];
        if(!c)return -1;
        if(s->escape)s->escape=false;
        else if(s->quote && c=='\\')s->escape=true;
        else if(c=='"')s->quote=!s->quote;
        else if(!s->quote){
            if(c=='{' || c=='['){if(++s->depth>3)return -1;}
            if(c=='}' || c==']'){
                if(--s->depth<0)return -1;
                if(!s->depth && i+1!=n)return -1;
            }
        }
    }
    memcpy(s->frame.data+pos,bytes,n);
    s->frame.len+=n;
    s->frame.data[s->frame.len]=0;
    return s->depth?0:1;
}

static const char *const mq_down[]={NULL,MQ_ROOT "down/weather",MQ_ROOT "down/codex",MQ_ROOT "down/message"};
static int mq_topic(const char *p,int len){
    for(int i=1;i<=3;i++)
        if(p && len==(int)strlen(mq_down[i]) && !memcmp(p,mq_down[i],len))return i;
    return 0;
}
// Feed the ESP-MQTT offset stream. A rejected topic invalidates continuations.
static int mq_chunk(mq_frame *f,int *total,int route,bool retained,int off,int size,const char *d,int n){
    if(off==0){
        f->route=0;
        if(route<1 || route>MQ_MESSAGE || size<0 || size>MQ_MAX ||
           (route==MQ_MESSAGE && (retained || !size)))return -1;
        f->route=route;f->len=0;*total=size;
    }
    if(!f->route || off!=f->len || size!=*total || n<0 || n>size-off || (!n && size)){
        f->route=0;return -1;
    }
    if(n)memcpy(f->data+off,d,n);
    f->len+=n;f->data[f->len]=0;
    return f->len==size;
}

static int mq_chars(const char *str){
    const unsigned char *s=(const unsigned char *)str;
    int count=0;
    bool visible=false;
    while(*s){
        unsigned cp=*s++;
        if(cp>=128){
            if(cp<194 || cp>244)return -1;
            int k=cp<224?1:cp<240?2:3;
            unsigned min=k==1?128:k==2?2048:65536;
            cp&=127u>>(k+1);
            while(k--){
                if((*s&192)!=128)return -1;
                cp=(cp<<6)|(*s++&63);
            }
            if(cp<min || cp>0x10ffff || (cp>=0xd800 && cp<=0xdfff))return -1;
        }
        if(cp<32 || (cp>=127 && cp<160) || (cp>=0x200b && cp<=0x200f) ||
           (cp>=0x2028 && cp<=0x202e) || (cp>=0x2066 && cp<=0x2069))return -1;
        if(cp!=32 && cp!=0x3000 && cp!=160)visible=true;
        count++;
    }
    return visible?count:-1;
}

// cJSON accepts floating point, embedded NUL and deep nesting by default.
// Bound the lexical subset before allocation, including negative integers.
static bool mq_lex(const char *s,int n){
    if(n<2 || n>MQ_MAX || *s!='{' || s[n-1]!='}' || s[n] || memchr(s,0,n))return false;
    bool q=false;
    int depth=0;
    for(int i=0;i<n;i++){
        unsigned char c=s[i];
        if(c<32)return false;
        if(c=='"'){q=!q;continue;}
        if(q){
            if(c=='\\'){
                if(++i>=n)return false;
                if(s[i]=='u'){
                    if(i+4>=n || !memcmp(s+i+1,"0000",4))return false;
                    for(int j=1;j<=4;j++)if(!strchr("0123456789abcdefABCDEF",s[i+j]))return false;
                    i+=4;
                }
            }
            continue;
        }
        if(c=='{' || c=='['){if(++depth>3)return false;}
        else if(c=='}' || c==']'){if(--depth<0)return false;}
        else if(c=='-' || (c>='0' && c<='9')){
            if(c=='-')i++;
            int start=i;
            while(i<n && s[i]>='0' && s[i]<='9')i++;
            if(i==start || i-start>10 || (i-start>1 && s[start]=='0') ||
               !strchr(" ,]}",s[i]))return false;
            i--;
        }
    }
    return !q && !depth;
}
#define MQ_GET(o,k) cJSON_GetObjectItemCaseSensitive(o,k)
static bool mq_keys(cJSON *o,const char *const *allowed,int n){
    if(!cJSON_IsObject(o))return false;
    unsigned mask=0;
    for(cJSON *p=o->child;p;p=p->next){
        int i=0;while(i<n && strcmp(p->string,allowed[i]))i++;
        if(i==n || (mask&(1u<<i)))return false;
        mask|=1u<<i;
    }
    return true;
}
#define MQ_KEYS(o,...) mq_keys(o,(const char*[]){__VA_ARGS__},sizeof((const char*[]){__VA_ARGS__})/sizeof(char*))
static bool mq_number(cJSON *v,double lo,double hi){
    return cJSON_IsNumber(v) && v->valuedouble>=lo && v->valuedouble<=hi;
}
static bool mq_question(cJSON *o,mq_packet *p){
    const char *name=cJSON_GetStringValue(MQ_GET(o,"name"));
    cJSON *a=MQ_GET(o,"arguments");
    if(!name || !cJSON_IsObject(a))return false;
    mq_prompt *u=&p->prompt;
#if MQ_ALLOW_SLEEP
    if(!strcmp(name,"watch_sleep") && !a->child){
        u->kind=MQ_SLEEP;strcpy(u->message,"Sleep display?");return true;
    }
#endif
    const char *text=cJSON_GetStringValue(MQ_GET(a,"message"));
    if(!text || mq_chars(text)<1 || mq_chars(text)>500)return false;
    strcpy(u->message,text);
    if(!strcmp(name,"notify")){
        if(!MQ_KEYS(a,"message","seconds","quiet"))return false;
        cJSON *sec=MQ_GET(a,"seconds"),*quiet=MQ_GET(a,"quiet");
        if((sec && !mq_number(sec,2,60)) || (quiet && !cJSON_IsBool(quiet)))return false;
        if(sec && p->until>p->ts+sec->valueint)p->until=p->ts+sec->valueint;
        u->kind=MQ_NOTIFY;return true;
    }
    cJSON *timeout=MQ_GET(a,"timeout_seconds");
    if(timeout && !mq_number(timeout,5,50))return false;
    int limit=timeout?timeout->valueint:45;
    if(p->until>p->ts+limit)p->until=p->ts+limit;
    if(!strcmp(name,"ask_text")){
        u->kind=MQ_TEXT;return MQ_KEYS(a,"message","timeout_seconds");
    }
    if(strcmp(name,"ask_choice") || !MQ_KEYS(a,"message","timeout_seconds","buttons"))return false;
    cJSON *buttons=MQ_GET(a,"buttons");
    if(!cJSON_IsArray(buttons))return false;
    for(cJSON *b=buttons->child;b;b=b->next){
        const char *v=cJSON_GetStringValue(b);
        if(!v || strlen(v)>24 || mq_chars(v)<1 || mq_chars(v)>7 || u->count>=4)return false;
        for(int i=0;i<u->count;i++)if(!strcmp(v,u->buttons[i]))return false;
        strcpy(u->buttons[u->count++],v);
    }
    u->kind=MQ_CHOICE;return u->count>0;
}
static bool mq_decode(const mq_frame *f,int64_t now,mq_packet *p){
    if(now<1704067200 || !mq_lex(f->data,f->len))return false;
    cJSON *o=cJSON_ParseWithLengthOpts(f->data,f->len+1,NULL,true);
    bool ok=false;
    *p=(mq_packet){.pct=-1};
    const char *id=cJSON_GetStringValue(MQ_GET(o,"id"));
    cJSON *ts=MQ_GET(o,"ts"),*ttl=MQ_GET(o,"ttl");
    if(!id || !*id || strlen(id)>32 || strspn(id,"-_abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789")!=strlen(id) ||
       !mq_number(MQ_GET(o,"v"),1,1) || !mq_number(ts,1704067200,now+5) || ts->valuedouble>4294967295.0)goto end;
    strcpy(p->id,id);p->ts=(int64_t)ts->valuedouble;
    p->route=MQ_GET(o,"celsius")?MQ_WEATHER:MQ_GET(o,"state")?MQ_CODEX:MQ_MESSAGE;
    if((f->route && p->route!=f->route) || !mq_number(ttl,1,p->route==MQ_WEATHER?3600:p->route==MQ_CODEX?120:60))goto end;
    p->until=p->ts+ttl->valueint;
    if(p->route==MQ_WEATHER){
        cJSON *temp=MQ_GET(o,"celsius"),*sky=MQ_GET(o,"sky");
        if(!MQ_KEYS(o,"v","id","ts","ttl","celsius","sky") || !mq_number(temp,-90,60) || !mq_number(sky,1,3))goto end;
        p->temp=temp->valueint;p->sky=sky->valueint;
    }else if(p->route==MQ_CODEX){
        const char *state=cJSON_GetStringValue(MQ_GET(o,"state"));
        cJSON *pct=MQ_GET(o,"remainingPct");
        if(!MQ_KEYS(o,"v","id","ts","ttl","state","remainingPct") || !state ||
           (!cJSON_IsNull(pct) && !mq_number(pct,0,100)))goto end;
        const char *states[]={"unknown","running","waiting","failed","done","idle"};
        while(p->code<6 && strcmp(state,states[p->code]))p->code++;
        if(p->code==6)goto end;
        if(cJSON_IsNumber(pct))p->pct=pct->valueint;
    }else if(!MQ_KEYS(o,"v","id","ts","ttl","name","arguments") || !mq_question(o,p))goto end;
    if(p->route==MQ_MESSAGE && p->prompt.kind!=MQ_SLEEP){
        cJSON *a=MQ_GET(o,"arguments");
        bool note=p->prompt.kind==MQ_NOTIFY;
        cJSON *t=MQ_GET(a,note?"seconds":"timeout_seconds");
        if(ttl->valueint!=(t?t->valueint:(note?5:45)))goto end;
    }
    ok=p->until>now;
end:
    cJSON_Delete(o);return ok;
}
static bool mq_response(mq_frame *f,const mq_packet *p,const mq_command *r,const char *status,int64_t now){
    cJSON *o=cJSON_CreateObject();
    bool ok=o && cJSON_AddNumberToObject(o,"v",1) && cJSON_AddStringToObject(o,"id",p->id) &&
        cJSON_AddNumberToObject(o,"ts",(double)now) && cJSON_AddNumberToObject(o,"ttl",60) &&
        cJSON_AddStringToObject(o,"status",status);
    if(ok && r && p->prompt.kind==MQ_CHOICE)
        ok=r->index>=0 && r->index<p->prompt.count && cJSON_AddNumberToObject(o,"index",r->index) &&
           cJSON_AddStringToObject(o,"button",p->prompt.buttons[r->index]);
    if(ok && r && p->prompt.kind==MQ_TEXT)
        ok=memchr(r->text,0,sizeof r->text) && mq_chars(r->text)>0 && cJSON_AddStringToObject(o,"text",r->text);
    ok=ok && cJSON_PrintPreallocated(o,f->data,sizeof f->data,false);
    if(ok)f->len=strlen(f->data);
    cJSON_Delete(o);return ok;
}
#undef MQ_KEYS
#undef MQ_GET
