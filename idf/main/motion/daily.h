#pragma once
#include "aos_step_detect.h"

enum { SAMPLE_MS=40, STILL_N=8 };
typedef enum { WRIST_NONE, WRIST_UP, WRIST_DOWN } wrist_event;
typedef struct { float x,y,up; } pose;
typedef struct {
    aos_step_detect_t gait;
    pose window[STILL_N];
    unsigned n,head;
    uint32_t last,armed_at,rest_at,lift_at,raised_at,last_face;
    bool armed,rested,lifted,looking,side_view;
} motion_state;
typedef struct { uint32_t version,day,steps; } day_record;
#define DAY_VERSION 0x2061501u

void motion_reset(motion_state *m);
wrist_event motion_feed(motion_state *m,uint32_t ms,int16_t x,int16_t y,int16_t z,unsigned *added);
bool day_update(day_record *d,uint32_t day,unsigned added);
