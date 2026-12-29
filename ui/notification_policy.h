#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

/* Exact ANCS bundle identifiers, not display names or notification text. */
typedef enum { NOTIFY_WECHAT, NOTIFY_QQ, NOTIFY_GPT, NOTIFY_PHONE, NOTIFY_OTHER, NOTIFY_GROUPS } notification_group;
typedef enum { NOTIFY_ACTIVE, NOTIFY_QUIET, NOTIFY_OFF, NOTIFY_MODES } notification_mode;
typedef struct { uint8_t version, mode[NOTIFY_GROUPS]; } notification_prefs;
#define NOTIFICATION_DEFAULT {1,{NOTIFY_ACTIVE,NOTIFY_QUIET,NOTIFY_QUIET,NOTIFY_QUIET,NOTIFY_QUIET}}
static inline notification_group notification_class(const char *bundle,uint8_t category){
    if(bundle && !strcmp(bundle,"com.tencent.xin"))return NOTIFY_WECHAT;
    if(bundle && !strcmp(bundle,"com.tencent.mqq"))return NOTIFY_QQ;
    if(bundle && !strcmp(bundle,"com.openai.chat"))return NOTIFY_GPT;
    if((category>=1 && category<=3) || (bundle && !strcmp(bundle,"com.apple.mobilephone")))return NOTIFY_PHONE;
    return NOTIFY_OTHER;
}
static inline bool notification_valid(const notification_prefs *p){
    if(p->version!=1)return false;
    for(unsigned i=0;i<NOTIFY_GROUPS;i++)if(p->mode[i]>=NOTIFY_MODES)return false;
    return true;
}
static inline bool notification_attention(notification_mode mode,unsigned action,uint8_t flags){
    /* Added notifications only, never ANCS Silent or PreExisting. */
    return mode==NOTIFY_ACTIVE && action==0 && !(flags&5);
}
