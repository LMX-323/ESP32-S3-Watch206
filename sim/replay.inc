// The first two traces match idf/main/frame_test.inc. Input is sampled by
// LVGL at the simulated time, so expensive frames skip intermediate points.
typedef struct { const char *name; watch_page from,to; int x,y,dx,dy; } gesture;
static const gesture route[]={
    {"control",HOME,CONTROL,171,117,0,120},
    {"control_back",CONTROL,HOME,205,490,0,-288},
    {"cards",HOME,CARDS,320,190,-192,0},
    {"cards_back",CARDS,HOME,75,195,198,0},
    {"apps",HOME,LAUNCHER,197,491,0,-234},
    {"apps_back",LAUNCHER,HOME,192,121,0,228},
    {"inbox",HOME,INBOX,72,210,202,0},
    {"inbox_back",INBOX,HOME,205,490,0,-288}
};
enum { ROUTES=sizeof(route)/sizeof(route[0]) };
static struct {
    lv_indev_t *device;
    uint64_t start, ready;
    unsigned index, first, release, limit;
    bool active, failed;
    FILE *csv,*summary;
} run;
extern bool alert_active(void);
static void trace_read(lv_indev_t *dev,lv_indev_data_t *p){
    const gesture *g=&route[run.index];
    unsigned elapsed=(unsigned)(now_us()-run.start);
    int t=LV_CLAMP(0,(int)(elapsed/1000)-60,360);
    p->point.x=g->x+t*g->dx/360;
    p->point.y=g->y+t*g->dy/360;
    if(elapsed>=420000){
        run.release=elapsed;
        p->state=LV_INDEV_STATE_RELEASED;
        lv_timer_pause(lv_indev_get_read_timer(dev));
    }else p->state=LV_INDEV_STATE_PRESSED;
    perf.x=p->point.x;perf.y=p->point.y;perf.pressed=elapsed<420000;
}
static void stop_trace(bool failed){
    if(run.device){
        lv_indev_delete(run.device);
        run.device=NULL;
    }
    perf.scene=0;
    perf.pressed=false;
    perf.previous=0;
    run.active=false;
    run.failed=failed;
    if(window)InvalidateRect(window,NULL,FALSE);
}
static bool start_route(unsigned limit){
    if(down || run.active || alert_active())return false;
    if(watch_asleep())watch_sleep(false);
    system_input();
    if(watch_current()!=HOME)watch_show(HOME);
    run.active=true;run.failed=false;run.index=0;run.limit=limit;
    run.ready=now_us()+400000;
    return true;
}
static void advance_route(void){
    if(!run.active || now_us()<run.ready)return;
    if(watch_asleep() || alert_active()){stop_trace(true);return;}
    if(run.device){
        if(now_us()-run.start<950000)return;
        const gesture *g=&route[run.index];
        frame_stats s=statistics(run.first);
        bool ok=run.release && watch_current()==g->to && s.n>0;
        if(run.summary){
            csv_frames(run.csv,run.first);
            fprintf(run.summary,"%s,%u,%u,%u,%u,%u,%.3f,%u,%u,%u,%u,%d\n",
                g->name,g->from,watch_current(),run.release,perf.count-run.first,
                s.n,s.fps,s.p50,s.p95,s.worst,s.slow,ok);
        }
        lv_indev_delete(run.device);
        run.device=NULL;
        if(!ok || ++run.index==run.limit){stop_trace(!ok);return;}
    }
    if(watch_current()!=route[run.index].from){stop_trace(true);return;}
    if(!run.index)reset_frames();
    run.first=perf.count;
    perf.scene=run.index+1;
    perf.previous=0;
    run.device=lv_indev_create();
    lv_indev_set_type(run.device,LV_INDEV_TYPE_POINTER);
    lv_indev_set_display(run.device,lv_display_get_default());
    lv_indev_set_read_cb(run.device,trace_read);
    perf.gesture_start=run.start=now_us();
    run.release=0;
    lv_indev_read(run.device);
    if(window)InvalidateRect(window,NULL,FALSE);
}
static int run_benchmark(bool pair){
    run.csv=fopen("frames.csv","w");
    run.summary=fopen("summary.csv","w");
    if(!run.csv || !run.summary)return 2;
    csv_header(run.csv);
    fputs("name,src,dst,release_us,frames,intervals,fps,p50_us,p95_us,max_us,over_33ms,ok\n",run.summary);
    if(!start_route(pair?2:ROUTES))return 3;
    while(run.active && perf.virtual_us<12000000){
        if(!run.index && !run.device && now_us()>=run.ready){
            // Retain the initial full-screen reference separately. A
            // gesture no longer has to dirty all 410 x 502 pixels.
            FILE *startup=fopen("startup.csv","w");
            if(!startup)return 2;
            csv_header(startup);csv_frames(startup,0);
            if(fclose(startup))return 4;
        }
        advance_route();
        unsigned delay=poll_delay(lv_timer_handler());
        if(delay>16)delay=16;
        perf.virtual_us+=delay?delay*1000:10;
    }
    int bad=ferror(run.csv) || ferror(run.summary) || run.failed || run.active;
    if(fclose(run.csv) || fclose(run.summary))bad=1;
    return bad?4:0;
}
static wchar_t profile_path[MAX_PATH];
static bool read_options(const char *args){
    DWORD len=GetModuleFileNameW(NULL,profile_path,MAX_PATH);
    if(!len || len>=MAX_PATH-24)return false;
    wchar_t *part=wcsrchr(profile_path,L'\\');
    if(!part)return false;
    wcscpy(part+1,L"Watch206.ini");
    perf.cpu_scale=GetPrivateProfileIntW(L"timing",L"cpu_permille",1000,profile_path);
    perf.setup_us=GetPrivateProfileIntW(L"timing",L"setup_us",185,profile_path);
    perf.fitted=GetPrivateProfileIntW(L"timing",L"fitted",0,profile_path)==1;
    if(!perf.fitted && GetPrivateProfileIntW(L"timing",L"reader_profile",0,profile_path)==1){
        perf.task_ns=GetPrivateProfileIntW(L"timing",L"task_ns",0,profile_path);
        perf.large_px_ns=GetPrivateProfileIntW(L"timing",L"large_px_ns",0,profile_path);
    }
    perf.enabled=true;
    perf.bench=strstr(args,"--bench")!=NULL;
    const char *p;
    if((p=strstr(args,"--mhz=")))perf.mhz=atoi(p+6);
    if((p=strstr(args,"--cpu="))){
        perf.cpu_scale=atoi(p+6);perf.fitted=false;
        perf.task_ns=perf.large_px_ns=0; // absolute override, including FRAMETEST fits
    }
    if((p=strstr(args,"--setup="))){perf.setup_us=atoi(p+8);perf.fitted=false;}
    return (perf.mhz==40 || perf.mhz==80 || (!perf.mhz && !perf.bench)) &&
           perf.cpu_scale>=100 && perf.cpu_scale<=5000 && perf.setup_us<=1000 &&
           perf.task_ns<=500000 && perf.large_px_ns<=1000;
}
