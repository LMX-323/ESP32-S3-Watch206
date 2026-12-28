// Daily motion always owns the sensor, including during debug capture.
#include "daily.h"
#include "freertos/queue.h"
enum { STORE_DAY=8, DAILY_GOAL=8000 };
typedef struct {
    uint32_t total,ms;
    wrist_event event;
    bool online;
} imu_report;
static QueueHandle_t motion_queue;
static day_record today;
static bool day_dirty;
#ifdef WATCH206_IOS
static atomic_uint motor_samples;
#endif

static bool imu_set(i2c_master_dev_handle_t dev,uint8_t reg,uint8_t value){
    uint8_t msg[]={reg,value};
    return i2c_master_transmit(dev,msg,sizeof msg,40)==ESP_OK;
}
static i2c_master_dev_handle_t open_accel(void){
    const uint8_t addresses[]={0x6b,0x6a};
    for(unsigned i=0;i<sizeof addresses;i++){
        i2c_master_dev_handle_t dev=sensor_at(addresses[i]);
        if(!dev)continue;
        uint8_t id,ctrl;
        if(reg_read(dev,0,&id,1) && id==5 &&
           imu_set(dev,8,0) && imu_set(dev,2,0x40) &&
           imu_set(dev,3,0x16) && imu_set(dev,8,1) &&
           reg_read(dev,8,&ctrl,1) && (ctrl&3)==1){
            ESP_LOGI(TAG,"QMI8658 0x%02x accelerometer only, +/-4g",addresses[i]);
            return dev;
        }
        i2c_master_bus_rm_device(dev);
    }
    return NULL;
}
#ifdef WATCH206_IOS
#include "debug.inc"
#endif
static void motion_task(void *arg){
    (void)arg;
    motion_state state;
    imu_report report={0};
    for(;;){
        i2c_master_dev_handle_t dev=open_accel();
        if(!dev){
            ESP_LOGW(TAG,"QMI8658 unavailable, retrying");
            vTaskDelay(pdMS_TO_TICKS(10000));
            continue;
        }
#ifdef WATCH206_IOS
        unsigned phase=0,period=SAMPLE_MS;
        xSemaphoreTake(guard,portMAX_DELAY);
        imu=dev;
        xSemaphoreGive(guard);
#else
        const unsigned period=SAMPLE_MS;
#endif
        motion_reset(&state);
        unsigned failures=0;
        TickType_t tick=xTaskGetTickCount();
        for(;;){
            if(xTaskDelayUntil(&tick,pdMS_TO_TICKS(period))==pdFALSE){
                tick=xTaskGetTickCount();
            }
            int16_t xyz[6];
#ifdef WATCH206_IOS
            xSemaphoreTake(guard,portMAX_DELAY);
            bool active=running;
            // 20 ms grid for 50/10 Hz, 40 ms grid otherwise. Keep daily at 25 Hz.
            bool daily_due=(phase%40)==0;
            period=(!daily_due || (active && cfg.hz!=25))?20:40;
            bool take=active && (cfg.hz==50 || (cfg.hz==25?daily_due:phase%100==0));
            phase=(phase+period)%200;
            bool ok=reg_read(dev,0x35,(uint8_t *)xyz,take?12:6);
            if(take && ok)capture_frame(mono_ms(),xyz);
            if(active && !ok)errors++;
            if(!ok && failures>=4){
                imu=NULL;running=false;
            }
            xSemaphoreGive(guard);
            if(!ok){
#else
            if(!reg_read(dev,0x35,(uint8_t *)xyz,6)){
#endif
                if(++failures<5)continue;
                report.online=false;
                report.event=WRIST_NONE;
                xQueueSend(motion_queue,&report,0);
                break;
            }
            failures=0;
#ifdef WATCH206_IOS
            if(!daily_due)continue;
#endif
            uint32_t now=mono_ms();
#ifdef WATCH206_IOS
            if(atomic_load(&motor_samples)){
                atomic_fetch_sub(&motor_samples,1);
                ESP_LOGI(TAG,"VIB %u %d %d %d %d",(unsigned)now,
                         gpio_get_level(GPIO_NUM_18),xyz[0],xyz[1],xyz[2]);
            }
#endif
            unsigned added;
            wrist_event e=motion_feed(&state,now,xyz[0],xyz[1],xyz[2],&added);
            report.total+=added;
            if(added || e!=WRIST_NONE || !report.online || now-report.ms>=1000){
                report.event=e;
                report.ms=now;
                report.online=true;
                // Cumulative totals recover on the next report even if the UI stalls.
                xQueueSend(motion_queue,&report,0);
            }
        }
        i2c_master_bus_rm_device(dev);
        vTaskDelay(pdMS_TO_TICKS(2000));
    }
}
static uint32_t local_day(void){
    return wall_ms()?(uint32_t)(civil_ms()/86400000):0;
}
// Only the LVGL thread changes live data, display power and the saved day.
static void daily_tick(lv_timer_t *timer){
    // Sensor still samples at the same 25 Hz; only the UI drain cadence changes.
    static bool sleeping;
    bool now_asleep=watch_asleep();
    if(now_asleep!=sleeping){
        sleeping=now_asleep;
        lv_timer_set_period(timer,sleeping?(system_saver()?250:120):80);
    }
    static uint32_t received;
    static uint64_t next_day_check,save_at;
    static bool online;
    uint64_t now=mono_ms();
    bool rollover=false;
    if(now>=next_day_check){
        rollover=day_update(&today,local_day(),0);
        next_day_check=now+1000;
    }
    imu_report r;
    while(xQueueReceive(motion_queue,&r,0)==pdTRUE){
        online=r.online;
        unsigned added=r.total-received;
        received=r.total;
        if(added){
            rollover|=day_update(&today,local_day(),added);
            day_dirty=true;
        }
        if(r.event!=WRIST_NONE && (uint32_t)mono_ms()-r.ms<500 &&
           lv_indev_get_state(input)!=LV_INDEV_STATE_PRESSED){
            system_wrist(r.event==WRIST_UP);
            lv_timer_ready(clock_timer);
        }
    }
    if(rollover){day_dirty=true;save_at=now;}
    if(day_dirty && ready){
        if(!save_at)save_at=now+300000;
        if(now>=save_at){
            day_dirty=!save(STORE_DAY,&today,sizeof today);
            if(day_dirty)ESP_LOGW(TAG,"Daily steps save failed");
            save_at=now+(day_dirty?30000:300000);
        }
    }
    unsigned goal=online?DAILY_GOAL:0;
    if(live.steps!=today.steps || live.goal!=goal){
        live.steps=today.steps;live.goal=goal;
        watch_update(&live);
    }
}
static void daily_start(void){
    if(load(STORE_DAY,&today,sizeof today)!=sizeof today || today.version!=DAY_VERSION)
        today=(day_record){.version=DAY_VERSION};
    day_dirty=day_update(&today,local_day(),0);
    live.steps=today.steps;
#ifdef WATCH206_IOS
    guard=xSemaphoreCreateMutex();
    if(!guard){ESP_LOGE(TAG,"IMU mutex unavailable");return;}
#endif
    motion_queue=xQueueCreate(8,sizeof(imu_report));
    if(!motion_queue || xTaskCreate(motion_task,"daily_imu",4096,NULL,4,NULL)!=pdPASS){
        ESP_LOGW(TAG,"Daily IMU task unavailable");
        return;
    }
    lv_timer_create(daily_tick,80,NULL);
}
