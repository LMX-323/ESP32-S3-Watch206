// Desktop only. Keep the firmware's single SW draw unit and observe its tasks.
// The private hooks are pinned to the same LVGL release as idf/dependencies.lock.
#include "src/core/lv_global.h"
#include "src/misc/lv_area_private.h"
#if LVGL_VERSION_MAJOR != 9 || LVGL_VERSION_MINOR != 5 || LVGL_VERSION_PATCH != 0
#error Watch206 profiling requires LVGL 9.5.0
#endif

enum { DMA_ROWS=38, FRAME_CAP=2048, WINDOW_FRAMES=120, SLOW_US=33333,
       SCENE_OPEN_APP=9, SCENE_CLOSE_APP };
typedef struct {
    uint64_t end;
    unsigned scene, page, interval, cost, draw_us, bus_us, pixels, chunks, tasks;
    unsigned scene_us, large_px, reused_px, stored_px, cleared_px;
    int x, y, root_x, root_y, pressed;
} frame_sample;
typedef struct {
    unsigned n, slow, p50, p95, worst;
    double fps;
} frame_stats;
static struct {
    bool enabled, bench, fitted, measuring_work;
    unsigned mhz, cpu_scale, setup_us, scene;
    unsigned task_ns, large_px_ns, billed_tasks, billed_large_px;
    uint64_t virtual_us, start, submit, bus_done, cycles, origin, previous, gesture_start;
    LARGE_INTEGER frequency, epoch;
    HANDLE alarm;
    frame_sample frame, log[FRAME_CAP];
    unsigned count;
    int x,y;
    bool pressed,was_moving;
} perf = {.mhz=40, .cpu_scale=1000, .setup_us=185};

static uint64_t now_us(void){
    if(perf.bench)return perf.virtual_us;
    LARGE_INTEGER v;
    QueryPerformanceCounter(&v);
    uint64_t ticks=(uint64_t)(v.QuadPart-perf.epoch.QuadPart);
    return ticks/perf.frequency.QuadPart*1000000 +
           ticks%perf.frequency.QuadPart*1000000/perf.frequency.QuadPart;
}
static uint32_t sim_ticks(void){return (uint32_t)(now_us()/1000);}
static void wait_until(uint64_t deadline){
    if(perf.bench){perf.virtual_us=deadline;return;}
    // One wait per completed frame. Per-tile Sleep() would add 14 scheduler delays.
    uint64_t now=now_us();
    if(now>=deadline)return;
    LARGE_INTEGER due;
    due.QuadPart=-(LONGLONG)(deadline-now)*10;
    if(perf.alarm && SetWaitableTimer(perf.alarm,&due,0,NULL,NULL,FALSE))
        WaitForSingleObject(perf.alarm,INFINITE);
    else Sleep((DWORD)((deadline-now+999)/1000));
}
static void wait_messages(DWORD delay){
    // Avoid the coarse default Windows timeout on 4/8/12/16 ms wakeups.
    LARGE_INTEGER due;
    due.QuadPart=-(LONGLONG)delay*10000;
    if(delay && delay<1000 && perf.alarm && SetWaitableTimer(perf.alarm,&due,0,NULL,NULL,FALSE))
        MsgWaitForMultipleObjectsEx(1,&perf.alarm,INFINITE,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
    else MsgWaitForMultipleObjectsEx(0,NULL,delay,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
}
static void reset_frames(void){
    perf.origin=now_us();
    perf.previous=perf.count=0;
    perf.was_moving=false;
}
static int compare_us(const void *a,const void *b){
    unsigned x=*(const unsigned*)a,y=*(const unsigned*)b;
    return (x>y)-(x<y);
}
static frame_stats statistics(unsigned first){
    frame_stats s={0};
    unsigned times[FRAME_CAP];
    uint64_t total=0;
    if(perf.count-first>FRAME_CAP)first=perf.count-FRAME_CAP;
    for(unsigned i=first;i<perf.count;i++){
        unsigned dt=perf.log[i%FRAME_CAP].interval;
        if(!dt)continue;
        times[s.n++]=dt;
        total+=dt;
        if(dt>SLOW_US)s.slow++;
    }
    if(s.n){
        qsort(times,s.n,sizeof(*times),compare_us);
        s.fps=1000000.0*s.n/total;
        s.p50=times[(s.n-1)/2];
        s.p95=times[(s.n*95-1)/100];
        s.worst=times[s.n-1];
    }
    return s;
}
static void csv_header(FILE *out){
    fputs("scene,page,end_us,interval_us,frame_us,draw_us,qspi_us,pixels,chunks,tasks,"
          "mhz,cpu_permille,setup_us,scene_us,x,y,pressed,root_x,root_y,large_px,task_ns,large_px_ns,"
          "reused_px,stored_px,cleared_px\n",out);
}
static void csv_frames(FILE *out,unsigned first){
    if(perf.count-first>FRAME_CAP)first=perf.count-FRAME_CAP;
    for(unsigned i=first;i<perf.count;i++){
        frame_sample f=perf.log[i%FRAME_CAP];
        fprintf(out,"%u,%u,%llu,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%d,%d,%d,%d,%d,%u,%u,%u,%u,%u,%u\n",
            f.scene,f.page,(unsigned long long)f.end,f.interval,f.cost,f.draw_us,f.bus_us,
            f.pixels,f.chunks,f.tasks,perf.mhz,perf.cpu_scale,perf.setup_us,
            f.scene_us,f.x,f.y,f.pressed,f.root_x,f.root_y,f.large_px,perf.task_ns,perf.large_px_ns,
            f.reused_px,f.stored_px,f.cleared_px);
    }
}
static void align_dirty(lv_event_t *e){
    // Mirrors idf/main/board.inc, including the even right and bottom extents.
    lv_area_t *a=lv_event_get_param(e);
    a->x1&=~1;a->x2|=1;
    a->y1&=~1;a->y2|=1;
}

static int32_t (*sw_evaluate)(lv_draw_unit_t *,lv_draw_task_t *);
void sim_raster_work(unsigned cached,unsigned stored,unsigned cleared){
    if(!perf.enabled && !perf.measuring_work)return;
    perf.frame.reused_px+=cached;
    perf.frame.stored_px+=stored;
    perf.frame.cleared_px+=cleared;
    // PSRAM reads/writes bypass the SW draw unit. Bill these separately
    // instead of modelling the copies as free. These weights are estimates.
    perf.cycles+=8ull*(cached+stored)+2ull*cleared;
}
static int32_t count_draw(lv_draw_unit_t *unit,lv_draw_task_t *t){
    // Starting estimates in cycles, not measurements. Clip before charging:
    // the same object can be visited repeatedly in separate DMA strips.
    lv_area_t a;
    if(lv_area_intersect(&a,&t->_real_area,&t->clip_area)){
        unsigned n=lv_area_get_size(&a), rate;
        switch(t->type){
        case LV_DRAW_TASK_TYPE_FILL:{
            const lv_draw_fill_dsc_t *fill=t->draw_dsc;
            rate=fill->opa<LV_OPA_COVER || fill->grad.dir!=LV_GRAD_DIR_NONE?16:
                 fill->radius?5:2;
            break;
        }
        case LV_DRAW_TASK_TYPE_LABEL:case LV_DRAW_TASK_TYPE_LETTER:rate=10;break;
        case LV_DRAW_TASK_TYPE_IMAGE:case LV_DRAW_TASK_TYPE_LAYER:rate=22;break;
        case LV_DRAW_TASK_TYPE_BOX_SHADOW:case LV_DRAW_TASK_TYPE_BLUR:rate=32;break;
        case LV_DRAW_TASK_TYPE_BORDER:case LV_DRAW_TASK_TYPE_ARC:rate=5;break;
        default:rate=12;break;
        }
        perf.cycles+=1500+(uint64_t)n*rate;
        perf.frame.tasks++;
        if(t->type==LV_DRAW_TASK_TYPE_LABEL){
            const lv_draw_label_dsc_t *label=t->draw_dsc;
            if(label->font && label->font->line_height>=60)perf.frame.large_px+=n;
        }
    }
    return sw_evaluate(unit,t);
}
static void start_frame(lv_event_t *e){
    (void)e;
    perf.start=perf.submit=perf.bus_done=now_us();
    perf.frame=(frame_sample){.scene=perf.scene,.page=watch_current()};
    perf.billed_tasks=perf.billed_large_px=0;
    perf.cycles=24000; // layout and refresh bookkeeping
}
static void time_chunk(unsigned n,bool last){
    frame_sample *f=&perf.frame;
    f->pixels+=n;
    f->chunks++;
    if(perf.mhz){
        // A can be transmitted while B is drawn. A third strip needs A back.
        // RGB565 swap and traversal are charged even on plain fills.
        unsigned draw=(unsigned)(((perf.cycles+3ull*n+4800)*perf.cpu_scale+239999)/240000);
        // The reader fit is CPU-only. Charge each clipped draw task once on
        // the strip that produced it, before overlapping with the QSPI bus.
        uint64_t extra=(uint64_t)(f->tasks-perf.billed_tasks)*perf.task_ns+
                       (uint64_t)(f->large_px-perf.billed_large_px)*perf.large_px_ns;
        draw+=(unsigned)((extra+500)/1000);
        perf.billed_tasks=f->tasks;
        perf.billed_large_px=f->large_px;
        unsigned bus=perf.setup_us+(4*n+perf.mhz-1)/perf.mhz;
        f->draw_us+=draw;
        f->bus_us+=bus;
        perf.submit+=draw;
        if(perf.submit<perf.bus_done)perf.submit=perf.bus_done;
        perf.bus_done=perf.submit+bus;
    }
    perf.cycles=0;
    if(!last)return;
    if(perf.mhz)wait_until(perf.bus_done);
    uint64_t end=now_us();
    f->cost=(unsigned)(end-perf.start);
    if(!perf.mhz)f->draw_us=f->cost;
    f->end=end-perf.origin;
    extern lv_obj_t *root;
    f->scene_us=perf.scene?(unsigned)(end-perf.gesture_start):0;
    f->x=perf.x;f->y=perf.y;f->pressed=perf.pressed;
    if(root){f->root_x=lv_obj_get_x(root);f->root_y=lv_obj_get_y(root);}
    bool moving=down || lv_anim_count_running()>0;
    uint64_t gap=end-perf.previous;
    // Don't turn time spent looking at a static face into animation jank.
    bool held=perf.scene && perf.scene<SCENE_OPEN_APP && perf.previous<perf.gesture_start+60000;
    if(perf.previous && !held && (perf.scene || perf.was_moving || gap<=150000))
        f->interval=(unsigned)gap;
    perf.was_moving=moving;
    perf.previous=end;
    perf.log[perf.count++%FRAME_CAP]=*f;
}
static void timing_init(lv_display_t *d){
    if(!perf.enabled)return;
    QueryPerformanceFrequency(&perf.frequency);
    QueryPerformanceCounter(&perf.epoch);
    if(!perf.bench){
        perf.alarm=CreateWaitableTimerExW(NULL,NULL,0x2,TIMER_ALL_ACCESS);
        if(!perf.alarm)perf.alarm=CreateWaitableTimerW(NULL,FALSE,NULL);
    }
    lv_tick_set_cb(sim_ticks);
    lv_display_add_event_cb(d,start_frame,LV_EVENT_REFR_START,NULL);
    lv_draw_unit_t *sw=LV_GLOBAL_DEFAULT()->draw_info.unit_head;
    sw_evaluate=sw->evaluate_cb;
    sw->evaluate_cb=count_draw;
    reset_frames();
}
static unsigned poll_delay(unsigned delay){
    // S4.1 FreeRTOS tick = 4 ms. Never add an extra period to overdue work.
    if(!perf.mhz || !delay || delay>1000)return delay;
    return (delay+3u)&~3u;
}
