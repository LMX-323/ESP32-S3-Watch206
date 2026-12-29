// USB-only test build. The four fixed gestures match sim/replay.inc.
extern bool alert_active(void);
extern void __real_lv_display_flush_ready(lv_display_t *);
enum { TRACE_CAP=96 };
typedef struct {
    unsigned start,first,last,done,pixels,chunks,wait,page,reused;
} trace_frame;
static trace_frame trace_rows[TRACE_CAP];
static portMUX_TYPE trace_mux=portMUX_INITIALIZER_UNLOCKED;
static struct {
    bool recording,aborted,overflow;
    int x,y,dy;
    unsigned count,submitted,touch_count,release,wait_start;
    int64_t start;
    trace_frame drawing;
} trace;

// LVGL can start drawing frame B before the final DMA of frame A completes.
// Copy A's measurements before dispatching its last strip. At most one final
// strip can be in flight, since LVGL waits before reusing the other buffer.
static void trace_event(lv_event_t *e){
    lv_event_code_t code=lv_event_get_code(e);
    trace_frame *r=&trace.drawing;
    if(code==LV_EVENT_REFR_START){
        // A real touch/alert may also arrive after the virtual finger lifts.
        if(presses!=trace.touch_count || watch_asleep() || alert_active())trace.aborted=true;
        *r=(trace_frame){.start=(unsigned)(esp_timer_get_time()-trace.start)};
    }else if(code==LV_EVENT_FLUSH_WAIT_START){
        trace.wait_start=(unsigned)(esp_timer_get_time()-trace.start);
    }else if(code==LV_EVENT_FLUSH_WAIT_FINISH){
        r->wait+=(unsigned)(esp_timer_get_time()-trace.start)-trace.wait_start;
    }else if(code==LV_EVENT_FLUSH_START){
        unsigned now=(unsigned)(esp_timer_get_time()-trace.start);
        if(!r->chunks)r->first=now;
        r->chunks++;
        r->pixels+=lv_area_get_size(lv_event_get_param(e));
        if(!lv_display_flush_is_last(lv_event_get_target(e)))return;
        r->last=now;
        r->page=watch_current();
        r->reused=watch_reused_pixels();
        portENTER_CRITICAL(&trace_mux);
        if(trace.submitted<TRACE_CAP)trace_rows[trace.submitted++]=*r;
        else trace.overflow=true;
        portEXIT_CRITICAL(&trace_mux);
    }
}

void __wrap_lv_display_flush_ready(lv_display_t *d){
    if(lv_display_flush_is_last(d)){
        portENTER_CRITICAL_ISR(&trace_mux);
        // Ignore a transfer already in flight before trace_event was installed.
        if(trace.recording && trace.count<trace.submitted)
            trace_rows[trace.count++].done=(unsigned)(esp_timer_get_time()-trace.start);
        portEXIT_CRITICAL_ISR(&trace_mux);
    }
    __real_lv_display_flush_ready(d);
}

static void replay_swipe(lv_indev_t *dev,lv_indev_data_t *p){
    if(presses!=trace.touch_count || alert_active() || watch_asleep()){
        trace.aborted=true;
        lv_indev_reset(dev,NULL);
    }
    unsigned us=(unsigned)(esp_timer_get_time()-trace.start);
    int travel=LV_CLAMP(0,(int)(us/1000)-60,360);
    p->point.x=trace.x;
    p->point.y=trace.y+travel*trace.dy/360;
    if(trace.aborted || us>=420000){
        if(!trace.release)trace.release=us;
        p->state=LV_INDEV_STATE_RELEASED;
        lv_timer_pause(lv_indev_get_read_timer(dev));
    }else p->state=LV_INDEV_STATE_PRESSED;
}

static void frame_test(unsigned id,watch_page panel,bool detailed){
    if(!lvgl_port_lock(500)){reply(false,id,"ERR LOCK");return;}
    watch_page src=watch_current();
    if((src!=HOME && src!=panel) || watch_asleep() || alert_active() ||
       lv_indev_get_state(input)==LV_INDEV_STATE_PRESSED){
        bool asleep=watch_asleep();
        lvgl_port_unlock();reply(false,id,"ERR PAGE %d %d",src,asleep);return;
    }
    lv_indev_t *dev=lv_indev_create();
    if(!dev){lvgl_port_unlock();reply(false,id,"ERR RAM");return;}
    lv_display_t *display=lv_display_get_default();
    lv_indev_set_type(dev,LV_INDEV_TYPE_POINTER);
    lv_indev_set_display(dev,display);
    lv_indev_set_read_cb(dev,replay_swipe);
    lv_display_add_event_cb(display,trace_event,LV_EVENT_ALL,NULL);
    bool back=src==panel,apps=panel==LAUNCHER;
    portENTER_CRITICAL(&trace_mux);
    trace=(typeof(trace)){.recording=true,.touch_count=presses,.start=esp_timer_get_time(),
        .x=apps?(back?192:197):(back?205:171),
        .y=apps?(back?121:491):(back?490:117),
        .dy=apps?(back?228:-234):(back?-288:120)};
    portEXIT_CRITICAL(&trace_mux);
    lv_indev_read(dev);
    lvgl_port_unlock();
    lvgl_port_task_wake(LVGL_PORT_EVENT_USER,NULL);
    vTaskDelay(pdMS_TO_TICKS(950));
    lvgl_port_lock(0);
    lv_display_remove_event_cb_with_user_data(display,trace_event,NULL);
    if(!trace.release)lv_indev_reset(dev,NULL);
    lv_indev_delete(dev);
    portENTER_CRITICAL(&trace_mux);
    trace.recording=false;
    portEXIT_CRITICAL(&trace_mux);
    watch_page dst=watch_current();
    unsigned compositor=watch_compositor_enabled(),face=watch_face(),saver=system_saver();
    const char *error=NULL;
    if(presses!=trace.touch_count)error="TOUCH";
    else if(trace.aborted || watch_asleep() || alert_active())error="INTERRUPT";
    else if(trace.overflow || trace.count!=trace.submitted)error="TRUNCATED";
    else if(trace.release<420000 || trace.release>=950000 ||
            esp_timer_get_time()-trace.start>1100000)error="TIMEOUT";
    else if(!trace.count || dst!=(back?HOME:panel))error="SWIPE";
    lvgl_port_unlock();
    if(error){reply(false,id,"ERR %s %d %d %u %u",error,src,dst,trace.release,trace.count);return;}
    // Never print from the animation path or ISR. The legacy command keeps
    // the original FRAME and OK format used by sim-capture and sim-calibrate.
    for(unsigned i=0;i<trace.count;i++){
        const trace_frame *r=&trace_rows[i];
        if(detailed)reply(false,id,"TRACE %u %u %u %u %u %u %u %u %u",
            r->start,r->first,r->last,r->done,r->pixels,r->chunks,r->wait,r->page,r->reused);
        else reply(false,id,"FRAME %u",r->done);
    }
    if(detailed)reply(false,id,"OK %d %d %u %u %u %u %u %u %u",
        src,dst,trace.release,trace.count,compositor,(unsigned)WATCH206_QSPI_HZ,
        (unsigned)WATCH206_DMA_ROWS,face,saver);
    else reply(false,id,"OK %d %d %u %u",src,dst,trace.release,trace.count);
}
