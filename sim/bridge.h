#pragma once
#include "../ui/bridge.h"

// Local UI fixture only. Never serialize the struct or accept external input.
static bridge_snapshot fixture={
    .version=BR_VERSION,.tasks={{1,BR_RUNNING},{1,BR_WAITING},{1,BR_FAILED}},.primary_used=28
};
static bool demo_down;
static bool demo_send(void){
    fixture.sequence++;
    fixture.sampled_ms=svc_mono_ms();
    uint64_t now=svc_wall_ms()/1000;
    fixture.reset_utc=fixture.primary_used<0 || !now?0:now+3600;
    return bridge_receive(&fixture,true);
}
static bool demo_key(WPARAM key){
    if(key=='B'){
        demo_down=!demo_down;
        if(demo_down){bridge_disconnect();return true;}
        return demo_send();
    }
    if(demo_down)return false;
    bridge_task *task=&fixture.tasks[bridge_index()];
    switch(key){
    case 'Q':fixture.primary_used=fixture.primary_used<0?28:-1;break;
    case 'V':
        if(task->state>=BR_FAILED){task->turn++;task->state=BR_RUNNING;}
        else task->state=task->state==BR_RUNNING?BR_WAITING:BR_FAILED;
        break;
    case 'C':
        if(task->state==BR_DONE){task->turn++;task->state=BR_RUNNING;}
        else {if(task->state==BR_FAILED)task->turn++;task->state=BR_DONE;}
        break;
    case 'X':
        if(bridge_state()==BR_STALE)return demo_send();
        bridge_expire();
        return true;
    default:return false;
    }
    return demo_send();
}
