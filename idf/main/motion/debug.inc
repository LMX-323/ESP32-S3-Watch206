#include "esp_netif.h"
// One QMI owner. All sensor changes and ring accesses hold guard.
#include "../steps.h"
extern unsigned watch_transition_ms;
#define CAP 8192
#define PARAMS "%d %d %d %d %d"
#define VALUES(p) (p).hz,(p).threshold,(p).filter,(p).gap,(p).motion
typedef struct {
    unsigned ms,steps,mark,touches,fps,heap,battery,rev;
    int16_t raw[6],x,y;
    tuning p;
} record_t;
static record_t *ring;
static SemaphoreHandle_t guard;
static i2c_master_dev_handle_t imu;
static atomic_bool running;
static unsigned head,epoch,rev,errors;
static tuning cfg=BASELINE;
static detector ped;
static int64_t deadline;

static bool debug_enabled;
static int64_t debug_until;
static unsigned saved_motion;
static esp_netif_t *net;
static bool start_imu(void){
    if(!imu)return false;
    if(imu_set(imu,8,0) && imu_set(imu,4,0x56) && imu_set(imu,8,3))return true;
    imu_set(imu,8,1);
    return false;
}
static bool restore_imu(void){
    return !imu || (imu_set(imu,8,0) && imu_set(imu,8,1));
}
static void capture_frame(uint32_t now,const int16_t *raw){
    static record_t s;
    static unsigned prev,last,session;
    if(!head || session!=epoch){
        session=epoch;
        last=now;
        s=(record_t){.battery=101,.x=-1,.y=-1};
    }
    memcpy(s.raw,raw,sizeof s.raw);
    s.ms=now;s.p=cfg;s.rev=rev;
    s.mark=detect_step(&ped,cfg,now,raw[0],raw[1],raw[2]);
    s.steps=ped.count;
    s.heap=esp_get_free_heap_size();
    if(lvgl_port_lock(5)){
        s.touches=presses;s.battery=live.battery;
        lv_point_t pt;lv_indev_get_point(input,&pt);
        s.x=pt.x;s.y=pt.y;
        if(!head)prev=frames;
        if(now-last>=1000){
            s.fps=(frames-prev)*1000/(now-last);prev=frames;last=now;
        }
        lvgl_port_unlock();
    }
    ring[head++%CAP]=s;
}

