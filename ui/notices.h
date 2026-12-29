#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "notification_policy.h"
#define NOTICE_LIMIT 8
typedef struct {
    unsigned id,kind,h,m;
    bool read,scheduled,attention;
    uint32_t uid,group,dismiss_token;
    uint64_t sequence;
    char title[100],body[768],source[64],sender[100];
} notice;
typedef enum { PHONE_ADD, PHONE_MODIFY, PHONE_REMOVE } phone_action;
typedef struct {
    uint32_t session,uid;
    uint64_t sequence; // Local ordering metadata, not an ANCS field
    phone_action action;
    uint8_t category,flags,category_count;
    uint32_t group; // Nonzero for synthetic conversation summaries
    const char *title,*body,*source,*sender,*app;
    uint32_t dismiss_token;
} phone_event;

uint32_t phone_session(void);
bool phone_receive(const phone_event *event);
notification_mode notices_mode(notification_group group);
bool notices_mode_set(notification_group group,notification_mode mode);
void notices_policy_init(void);
bool phone_attention_allowed(const phone_event *event);
void notice_lock(bool locked);
bool notice_locked(void);
unsigned notice_arrival(void);
const notice *notice_at(unsigned index);

// UI-thread service interface.
void notices_connect(bool enabled);
void notices_local(unsigned kind,unsigned age,bool read);
notice *notices_find(unsigned id);
void notices_delete(unsigned id);
void shell_notices_changed(bool invalidate);
enum { NOTICE_BUILD, NOTICE_TIMER, NOTICE_PHONE, NOTICE_CALENDAR, NOTICE_ALARM, NOTICE_FOCUS, NOTICE_BREAK };
