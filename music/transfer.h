#pragma once
#include <stdint.h>
#include <stdbool.h>
enum { WF_LAN=410, WF_AP, WF_STOP };
typedef enum {WF_OFF, WF_START, WF_ON, WF_END, WF_NO_CARD, WF_NEED_WIFI, WF_BUSY, WF_ERROR, WF_EXPIRED} wf_phase;
typedef struct {
    wf_phase phase;
    bool ap;
    char ip[16],pin[9],password[13];
    unsigned activity,percent;
} wf_state;
void transfer_create(void);
void transfer_destroy(void);
void transfer_action(int op);
bool transfer_active(void);
#ifdef ESP_PLATFORM
void wf_request_mode(int op);
wf_state wf_status(void);
bool wf_listen(const wf_state *s,uint32_t address,uint32_t mask);
bool wf_shutdown(void);
bool wf_expired(void);
void wf_progress(wf_state *s);
#endif
