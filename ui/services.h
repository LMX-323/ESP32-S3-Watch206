#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

enum { STORE_FACE=1, STORE_OPTIONS, STORE_TIMER, STORE_LIMIT=32 };
enum { EVENT_TIMER=1, EVENT_POWER=2, EVENT_MINUTE=4 };
typedef void (*svc_listener)(unsigned events);
typedef struct {
    uint64_t (*mono)(void);
    uint64_t (*wall)(void); // Unix ms, 0 if unavailable
    size_t (*read)(unsigned key,void *dst,size_t cap);
    bool (*write)(unsigned key,const void *src,size_t n);
    void (*record)(unsigned event,unsigned value);
} svc_platform;
void svc_bind(svc_platform platform);
uint64_t svc_mono_ms(void);
uint64_t svc_wall_ms(void);
// Local civil fields encoded as Unix milliseconds, for calendar schedules only.
void svc_bind_local(uint64_t (*local_clock)(void));
uint64_t svc_local_ms(void);
size_t svc_read(unsigned key,void *dst,size_t cap);
bool svc_write(unsigned key,const void *src,size_t n);
bool svc_load_preferences(unsigned key);
bool svc_save_preferences(unsigned key);
bool svc_subscribe(svc_listener fn,unsigned mask);
void svc_unsubscribe(svc_listener fn);
void svc_publish(unsigned event,unsigned value);
bool svc_timer_save(unsigned duration,uint32_t left,bool running);
bool svc_timer_load(unsigned *duration,uint32_t *left,bool *running,bool *expired);
