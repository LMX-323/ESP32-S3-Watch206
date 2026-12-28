#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

// ANCS uses little-endian fields. Attribute 0 is a variable-length bundle
// identifier; only title and message take a maximum length in the request.
enum { IOS_TITLE=96, IOS_BODY=320, IOS_APP=255, IOS_QUEUE=16 };
typedef struct { uint8_t action,flags,category,count; uint32_t uid; } ios_event;
typedef struct {
    ios_event e;
    char app[IOS_APP+1],title[IOS_TITLE+1],body[IOS_BODY+1];
    uint32_t session,token;
    bool dismiss;
} ios_message;
typedef struct {
    uint8_t buf[5+12+IOS_APP+IOS_TITLE+IOS_BODY+255];
    size_t used;
    ios_message msg;
} ios_stream;

static uint32_t ios_u32(const uint8_t *p){
    return p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;
}
static bool ios_decode(const uint8_t *p,size_t n,ios_event *e){
    if(n!=8 || p[0]>2 || p[2]>11)return false;
    *e=(ios_event){p[0],p[1],p[2],p[3],ios_u32(p+4)};
    return true;
}
static bool ios_candidate(ios_event e){
    return (e.flags&16) && e.category!=1 && e.category!=2 && e.category!=3;
}
static bool ios_clear_label(const uint8_t *p,size_t n){
    static const char *const labels[]={"清除","清除通知","Dismiss","Clear","Clear Notification"};
    for(unsigned i=0;i<sizeof labels/sizeof *labels;i++)
        if(n==strlen(labels[i]) && !memcmp(p,labels[i],n))return true;
    return false;
}
static size_t ios_request(ios_stream *s,ios_event e,uint8_t cmd[13]){
    memset(s,0,sizeof *s);
    s->msg.e=e;
    const uint8_t raw[]={0,e.uid,e.uid>>8,e.uid>>16,e.uid>>24,0,1,IOS_TITLE,0,3,IOS_BODY&255,IOS_BODY>>8};
    memcpy(cmd,raw,sizeof raw);
    cmd[12]=7;
    return ios_candidate(e)?13:12;
}
// Return -1 for a malformed response, 0 for a partial message, 1 for completion.
static int ios_fragment(ios_stream *s,const uint8_t *p,size_t n){
    if(!n || n>sizeof s->buf-s->used)return -1;
    memcpy(s->buf+s->used,p,n);s->used+=n;
    if(s->used<5)return 0;
    if(s->buf[0] || ios_u32(s->buf+1)!=s->msg.e.uid)return -1;
    const uint8_t ids[]={0,1,3,7};
    const size_t caps[]={IOS_APP,IOS_TITLE,IOS_BODY,255};
    char *out[]={s->msg.app,s->msg.title,s->msg.body};
    size_t at=5;
    for(unsigned i=0;i<(ios_candidate(s->msg.e)?4:3);i++){
        if(s->used-at<3)return 0;
        size_t len=s->buf[at+1]+256u*s->buf[at+2];
        if(s->buf[at]!=ids[i] || len>caps[i])return -1;
        at+=3;
        if(s->used-at<len)return 0;
        if(i==3)s->msg.dismiss=ios_clear_label(s->buf+at,len);
        else {memcpy(out[i],s->buf+at,len);out[i][len]=0;}
        at+=len;
    }
    return at==s->used?1:-1;
}
