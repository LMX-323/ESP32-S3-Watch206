#include "daily.h"
#include <math.h>
#include <string.h>

void motion_reset(motion_state *m){
    memset(m,0,sizeof *m);
    aos_step_detect_init(&m->gait);
}

// Adapted from MCPWatch wrist_gesture.c (MIT). QMI is on the back of
// the 2.06 board. Track continuous 25 Hz samples instead of boot windows.
static pose recent(const motion_state *m,unsigned i){
    return m->window[(m->head+STILL_N-1-i)%STILL_N];
}
static bool steady(const motion_state *m,unsigned count,float tolerance,pose *out){
    if(m->n<count)return false;
    pose mean={0};
    for(unsigned i=0;i<count;i++){
        pose p=recent(m,i);
        mean.x+=p.x/count;mean.y+=p.y/count;mean.up+=p.up/count;
    }
    for(unsigned i=0;i<count;i++){
        pose p=recent(m,i);
        if(fabsf(p.x-mean.x)>tolerance || fabsf(p.y-mean.y)>tolerance ||
           fabsf(p.up-mean.up)>tolerance)return false;
    }
    *out=mean;
    float g2=mean.x*mean.x+mean.y*mean.y+mean.up*mean.up;
    return g2>=.86f*.86f && g2<=1.14f*1.14f;
}

// A supported forearm can still point the display upwards at rest.
static bool forearm_down(pose p){
    return p.x<.05f && p.y<-.35f;
}
static bool at_rest(pose p){
    return p.x<-.20f || forearm_down(p);
}
static bool side_pose(pose p){
    return p.x>=.50f && fabsf(p.y)<=.72f;
}
static void remember_start(motion_state *m,uint32_t ms,pose p,float g){
    pose start;
    if(steady(m,3,.18f,&start)){
        if(forearm_down(start)){m->rested=true;m->rest_at=ms;}
        if(start.up<=.35f){m->armed=true;m->armed_at=ms;}
    }
    if(ms-m->armed_at>2500)m->armed=false;
    if(ms-m->rest_at>2000)m->rested=m->lifted=false;
    if(m->rested && g>1.25f && p.x<.10f){m->lifted=true;m->lift_at=ms;}
    if(ms-m->lift_at>1500)m->lifted=false;
}

static bool raised(const motion_state *m,pose *view){
    // The X reversal and lift impulse are stronger evidence than Z alone.
    if(m->rested && m->lifted && steady(m,5,.20f,view) &&
       side_pose(*view) && view->up>=.05f)return true;
    // A conventional face-up glance can begin with no X reversal.
    if(m->armed && steady(m,6,.15f,view) && side_pose(*view) &&
       view->up>=.50f)return true;
    if(!steady(m,STILL_N,.15f,view))return false;
    if(m->rested && side_pose(*view)){
        if(view->up>=.05f)return true;
        // Near vertical or slightly over-rotated: require a deliberate lift.
        if(m->lifted && view->x>.72f && view->up>=-.55f)return true;
    }
    return m->armed && view->up>=.50f && !at_rest(*view);
}

static bool away(const motion_state *m,pose p){
    if(m->side_view && at_rest(p))return true;
    if(m->side_view && p.x>.35f && fabsf(p.y)<.82f && p.up>-.70f)return false;
    return p.up<=.35f;
}

wrist_event motion_feed(motion_state *m,uint32_t ms,int16_t x,int16_t y,int16_t z,unsigned *added){
    if(m->n && ms-m->last>160)motion_reset(m);
    m->last=ms;
    pose p={x/8192.f,y/8192.f,-z/8192.f};
    float g=sqrtf(p.x*p.x+p.y*p.y+p.up*p.up);
    *added=aos_step_detect_feed(&m->gait,ms,g);
    if(m->n<STILL_N)m->n++;
    m->window[m->head]=p;
    m->head=(m->head+1)%STILL_N;
    if(m->looking){
        if(!away(m,p))m->last_face=ms;
        // Keep observing through the UI's 800 ms minimum and its 80 ms poll.
        // A brief turn back to the display cancels a pending lower.
        if(ms-m->raised_at<960)return WRIST_NONE;
        pose lowered;
        if(ms-m->last_face>=200 && steady(m,5,.22f,&lowered) && away(m,lowered)){
            m->looking=false;
            remember_start(m,ms,p,g);
            return WRIST_DOWN;
        }
        if(ms-m->last_face>1500)m->looking=false;
        return WRIST_NONE;
    }
    remember_start(m,ms,p,g);
    pose view;
    if((m->armed || m->rested) && raised(m,&view)){
        m->side_view=m->rested && side_pose(view);
        m->armed=m->rested=m->lifted=false;
        m->looking=true;
        m->raised_at=m->last_face=ms;
        return WRIST_UP;
    }
    return WRIST_NONE;
}

// An invalid RTC must never erase a saved day. Adopt the first valid day
// for a session that started with no known date.
bool day_update(day_record *d,uint32_t day,unsigned added){
    bool changed=day && d->day!=day;
    if(changed){
        if(d->day)d->steps=0;
        d->day=day;
    }
    d->steps+=added;
    return changed;
}
