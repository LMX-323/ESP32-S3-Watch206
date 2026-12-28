// Instrumented USB-only builds. Never expose arbitrary touch injection.
// SPI completion, not LVGL's refresh timer or each 40-line DMA chunk.
extern bool alert_active(void);
extern void __real_lv_display_flush_ready(lv_display_t *);
static portMUX_TYPE trace_mux=portMUX_INITIALIZER_UNLOCKED;
static struct {
    bool recording,back,aborted;
    unsigned count,touch_count;
    int64_t start;
    uint32_t release,stamp[96];
} trace;

void __wrap_lv_display_flush_ready(lv_display_t *d){
    if(lv_display_flush_is_last(d)){
        portENTER_CRITICAL_ISR(&trace_mux);
        if(trace.recording && trace.count<96)
            trace.stamp[trace.count++]=(uint32_t)(esp_timer_get_time()-trace.start);
        portEXIT_CRITICAL_ISR(&trace_mux);
    }
    __real_lv_display_flush_ready(d);
}

static void replay_swipe(lv_indev_t *dev,lv_indev_data_t *p){
    if(presses!=trace.touch_count || alert_active() || watch_asleep()){
        trace.aborted=true;
        lv_indev_reset(dev,NULL);
    }
    uint32_t us=(uint32_t)(esp_timer_get_time()-trace.start);
    int travel=LV_CLAMP(0,(int)(us/1000)-60,360);
    p->point.x=trace.back?205:171;
    p->point.y=trace.back?490-travel*8/10:117+travel/3;
    if(trace.aborted || us>=420000){
        if(!trace.release)trace.release=us;
        p->state=LV_INDEV_STATE_RELEASED;
        lv_timer_pause(lv_indev_get_read_timer(dev));
    }else p->state=LV_INDEV_STATE_PRESSED;
}

static void frame_test(unsigned id){
    if(!lvgl_port_lock(500)){reply(false,id,"ERR LOCK");return;}
    watch_page src=watch_current();
    if((src!=HOME && src!=CONTROL) || watch_asleep() || alert_active() ||
       lv_indev_get_state(input)==LV_INDEV_STATE_PRESSED){
        lvgl_port_unlock();reply(false,id,"ERR PAGE %d %d",src,watch_asleep());return;
    }
    lv_indev_t *dev=lv_indev_create();
    if(!dev){lvgl_port_unlock();reply(false,id,"ERR RAM");return;}
    lv_indev_set_type(dev,LV_INDEV_TYPE_POINTER);
    lv_indev_set_display(dev,lv_display_get_default());
    lv_indev_set_read_cb(dev,replay_swipe);
    portENTER_CRITICAL(&trace_mux);
    trace=(typeof(trace)){.recording=true,.back=src==CONTROL,
        .touch_count=presses,.start=esp_timer_get_time()};
    portEXIT_CRITICAL(&trace_mux);
    lv_indev_read(dev);
    lvgl_port_unlock();
    lvgl_port_task_wake(LVGL_PORT_EVENT_USER,NULL);
    vTaskDelay(pdMS_TO_TICKS(950));
    lvgl_port_lock(0);
    lv_indev_delete(dev);
    portENTER_CRITICAL(&trace_mux);
    trace.recording=false;
    portEXIT_CRITICAL(&trace_mux);
    watch_page dst=watch_current();
    bool valid=!trace.aborted && trace.release && presses==trace.touch_count &&
               dst==(src==CONTROL?HOME:CONTROL) && !alert_active();
    lvgl_port_unlock();
    for(unsigned i=0;i<trace.count;i++)reply(false,id,"FRAME %u",(unsigned)trace.stamp[i]);
    reply(false,id,"%s %d %d %u %u",valid?"OK":"ERR SWIPE",src,dst,(unsigned)trace.release,trace.count);
}
