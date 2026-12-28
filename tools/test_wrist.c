// Host replay of the daily IMU and the real LVGL display policy, without USB.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "daily.h"
#include "internal.h"
#include "wireless.h"
#include "power_policy.h"

void ios_dismiss(uint32_t token){(void)token;}
static void flush(lv_display_t *d,const lv_area_t *area,uint8_t *pixels){
    lv_display_flush_ready(d);
}
static void advance(unsigned ms){
    lv_tick_inc(ms);
    lv_timer_handler();
}
static void test_policy(void){
    unsigned normal=system_options();
    watch_sleep(true);
    const unsigned blocked[]={1u<<14,1u<<12,1u<<13}; // disabled, DND, saver
    for(unsigned i=0;i<3;i++){
        system_restore(normal|blocked[i]);
        system_wrist(true);
        assert(watch_asleep());
    }
    system_restore(normal);
    system_wrist(true);
    assert(!watch_asleep());
    advance(1000);
    system_input();
    advance(1000);
    system_wrist(false);
    assert(!watch_asleep());
    watch_sleep(true);
    system_wrist(true);
    advance(1000);
    assert(power_lock(3,5000));
    system_wrist(false);
    assert(!watch_asleep());
    power_unlock(3);
    watch_sleep(true);
    system_wrist(true);
    advance(1000);
    watch_show(ACTIVITY);
    system_wrist(false);
    assert(!watch_asleep());
    watch_show(HOME);
    watch_sleep(true);
}

static unsigned applied;
static void brightness_probe(unsigned n){applied=n;}
static void test_saver(void){
    uint32_t original=system_options();
    // Awake with 100% preferred brightness, 60s timeout.
    uint32_t normal=(original & ~(127u|(3u<<7)|(1u<<13)))|100u|(3u<<7);
    watch_sleep(false);
    watch_bind_brightness(brightness_probe);
    assert(system_restore(normal));
    assert(applied==100 && system_effective_timeout()==60);
    assert(system_restore(normal|(1u<<13)));
    assert(system_saver() && system_brightness()==100 && applied==45 && system_effective_timeout()==15);
    system_input();
    advance(14900);
    assert(!watch_asleep());
    advance(200);
    assert(watch_asleep() && applied==0);
    watch_sleep(false);
    assert(applied==45);
    assert(power_lock(99,30000));
    advance(16000);
    assert(!watch_asleep());
    assert(power_unlock(99));
    // Use fresh input, confirm normal brightness/timeout restoration.
    system_input();
    assert(system_restore(normal));
    assert(!system_saver() && applied==100 && system_effective_timeout()==60);
    assert(policy_timeout(0,true)==15 && policy_timeout(0,false)==0);
    assert(policy_brightness(20,true,false)==20 && policy_brightness(100,true,true)==100);
    power_aod(true);
    watch_sleep(true);
    assert(power_state()==P_AOD && applied==10);
    assert(system_restore(normal|(1u<<13)));
    assert(power_state()==P_SLEEP && applied==0);
    assert(system_restore(normal));
    assert(power_state()==P_AOD && applied==10);
    power_aod(false);
    watch_sleep(false);
    assert(policy_mqtt_wait(true,true,false,false)==5000);
    assert(policy_mqtt_wait(true,false,false,false)==500);
    assert(policy_mqtt_wait(false,true,false,false)==500);
    for(int mask=0;mask<4;mask++)if(mask)assert(policy_mqtt_wait(true,true,mask&1,mask&2)==0);
    assert(policy_wireless_poll(true,true,true,true,false)==500);
    for(unsigned mask=0;mask<16;mask++){
        bool busy=(mask&1)!=0, asleep=(mask&2)!=0, wifi=(mask&4)!=0, ble=(mask&8)!=0;
        assert(policy_wireless_poll(true,asleep,wifi,ble,busy)==((!busy&&asleep&&wifi&&ble)?500:200));
        assert(policy_wireless_poll(false,asleep,wifi,ble,busy)==200);
    }
    watch_sleep(false);
    system_restore(original);
    watch_bind_brightness(NULL);
    puts("PASS saver caps/timeout/rollback, awake lock, charging, radio idle policy");
}

static motion_state state;
static uint32_t now;
static void hold(unsigned frames,int x,int y,int z,wrist_event expected){
    wrist_event seen=WRIST_NONE;
    for(unsigned i=0;i<frames;i++){
        unsigned steps;
        now+=SAMPLE_MS;
        wrist_event e=motion_feed(&state,now,x,y,z,&steps);
        if(e){assert(seen==WRIST_NONE);seen=e;}
    }
    assert(seen==expected);
}
static void test_gestures(void){
    motion_reset(&state);
    now=UINT32_MAX-600;
    hold(16,-4000,-5600,-4700,WRIST_NONE);
    hold(16,7400,0,-3500,WRIST_UP);
    hold(6,-4000,-5600,-4700,WRIST_NONE); // quick dip before UI minimum
    hold(40,7400,0,-3500,WRIST_NONE);
    hold(3,-4000,-5600,-4700,WRIST_NONE); // short dip during reading
    hold(20,7400,0,-3500,WRIST_NONE);
    hold(12,-4000,-5600,-4700,WRIST_DOWN);
    hold(30,-4000,-5600,-4700,WRIST_NONE);
    now+=300;
    hold(25,7400,0,-3500,WRIST_NONE); // no stale start after a gap
    motion_reset(&state);
    hold(15,0,-8192,0,WRIST_NONE);
    hold(1,-5000,-9000,-5000,WRIST_NONE);
    hold(6,7700,0,-2500,WRIST_UP);
    hold(20,0,-8192,0,WRIST_NONE);
    hold(10,0,-8192,0,WRIST_DOWN);
    hold(20,0,0,-8192,WRIST_UP);
    hold(30,0,0,-8192,WRIST_NONE);
    hold(20,8192,0,0,WRIST_DOWN);
    motion_reset(&state);
    hold(20,-3400,-4600,-5800,WRIST_NONE);
    hold(30,7300,1800,3300,WRIST_NONE); // tilted, no lift impulse
    hold(20,-3400,-4600,-5800,WRIST_NONE);
    hold(1,-4800,-8000,-9200,WRIST_NONE);
    hold(25,7300,1800,3300,WRIST_UP);
    hold(15,-3400,-4600,-5800,WRIST_DOWN);
}

static void replay(void){
    char row[1024];
    assert(fgets(row,sizeof row,stdin) && !strncmp(row,"seq,ms,ax,ay,az,",16));
    unsigned start=0,prev=0,frames=0,up=0,down=0,steps=0;
    motion_reset(&state);
    while(fgets(row,sizeof row,stdin)){
        unsigned seq,ms,added;
        int x,y,z;
        assert(sscanf(row,"%u,%u,%d,%d,%d",&seq,&ms,&x,&y,&z)==5);
        if(!frames)start=prev=ms;
        advance(ms-prev);
        prev=ms;
        frames++;
        wrist_event e=motion_feed(&state,ms,x,y,z,&added);
        steps+=added;
        if(e==WRIST_NONE)continue;
        assert(watch_asleep()==(e==WRIST_UP));
        system_wrist(e==WRIST_UP);
        assert(watch_asleep()==(e==WRIST_DOWN));
        if(e==WRIST_UP)up++;else down++;
        printf("%6u ms %s\n",ms-start,e==WRIST_UP?"up":"down");
    }
    assert(frames>0);
    printf("frames=%u up=%u down=%u steps=%u\n",frames,up,down,steps);
}
int main(int argc,char **argv){
    static uint16_t pixels[W*40];
    lv_init();
    lv_display_t *display=lv_display_create(W,H);
    lv_display_set_buffers(display,pixels,NULL,sizeof pixels,LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(display,flush);
    watch_data model={.month=12,.day=27,.battery=75};
    watch_init(&model);
    wireless_ui_init();
    test_policy();
    test_saver();
    test_gestures();
    puts("PASS gesture timing, reset, wrap, side, standing, flat, UI protections");
    if(argc>1)replay();
    return 0;
}
