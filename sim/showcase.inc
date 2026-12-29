// A real-time path through the same LVGL pages as the board. Each PNG
// corresponds to one completed flush. Its name carries the simulated time
// in microseconds, so a recording preserves holds and missed frames.
static void show_wait(unsigned milliseconds){
    advance_clock(now_us()+(uint64_t)milliseconds*1000);
}
static void show_contact(int x,int y,bool pressed){
    px=x;py=y;down=pressed;
    lv_indev_read(mouse);
}
static void show_tap(int x,int y,unsigned after){
    show_contact(x,y,true);show_wait(90);
    show_contact(x,y,false);show_wait(after);
}
#ifdef WATCH206_MUSIC
static int run_player_trace(void){
    watch_show(MUSIC);show_wait(400);
    if(!music_snapshot().count)return 7;
    show_tap(181,127,420);
    if(!music_fullscreen())return 8;
    reset_frames();perf.gesture_start=now_us();perf.scene=SCENE_CLOSE_APP+2;
    show_tap(188,160,520);
    ++perf.scene;
    show_tap(188,160,520);
    FILE *out=fopen("frames.csv","w");if(!out)return 2;
    csv_header(out);csv_frames(out,0);
    if(fclose(out))return 3;
    return perf.count && !lv_anim_count_running() && music_fullscreen()?0:4;
}
#endif
static void show_swipe(int x,int y,int x2,int y2,unsigned ms){
    show_contact(x,y,true);show_wait(58);
    uint64_t start=now_us();
    while(now_us()-start<ms*1000u){
        show_wait(1);
        int t=LV_MIN(1000,(int)((now_us()-start)/ms));
        int u=t*t*(3000-2*t)/1000000;
        show_contact(x+(x2-x)*u/1000,y+(y2-y)*u/1000,true);
    }
    show_contact(x2,y2,false);
}
static int run_showcase(void){
    FILE *out=fopen("showcase.txt","w");
    if(!out)return 2;
#define SCENE(condition) do{int ok=!!(condition);fprintf(out,"%s %llums %s page=%d face=%u\n", \
    ok?"PASS":"FAIL",(unsigned long long)((now_us()-perf.gesture_start)/1000),#condition, \
    watch_current(),watch_face());fflush(out);if(!ok){fclose(out);return 6;}}while(0)
    watch_weather(1,23,true);show_wait(400);
    reset_frames();perf.gesture_start=now_us();perf.scene=SCENE_CLOSE_APP+1;
    if(capture_apps && !save_png("frame-0.png",&pixels[0][0],WIDTH))capture_failed=true;
    show_wait(430);
    show_swipe(197,461,197,148,312);show_wait(445);
    SCENE(watch_current()==LAUNCHER);
#ifdef WATCH206_MUSIC
    perf.scene=SCENE_CLOSE_APP+3;
    show_swipe(206,363,206,144,305);show_wait(385);
    show_swipe(206,113,206,327,298);show_wait(360);
    SCENE(watch_current()==LAUNCHER && !lv_anim_count_running());
    perf.scene=SCENE_CLOSE_APP+1;
#endif
    show_tap(78,100,760);SCENE(watch_current()==ACTIVITY);
    watch_back();show_wait(480);
    show_swipe(197,74,197,395,315);show_wait(440);
    SCENE(watch_current()==HOME);
    show_swipe(192,72,192,358,302);show_wait(420);
    SCENE(watch_current()==CONTROL);
#ifdef WATCH206_MUSIC
    show_swipe(160,155,301,155,248);show_wait(155);
#endif
    show_tap(294,406,345);show_tap(294,406,315);
    show_swipe(201,490,201,134,310);show_wait(445);
    SCENE(watch_current()==HOME && !system_saver());
    notices_local(NOTICE_CALENDAR,0,false);shell_notices_changed(false);show_wait(515);
    SCENE(ancs_key('N'));show_wait(520);
    show_swipe(48,204,318,204,300);show_wait(430);
    SCENE(watch_current()==INBOX);
    show_tap(158,145,475);
    show_swipe(72,145,320,145,280);show_wait(390);
    SCENE(system_count()==1);
    show_swipe(349,179,79,179,274);show_wait(470);
    SCENE(watch_current()==HOME);
    show_swipe(336,172,61,172,280);show_wait(490);
    SCENE(watch_current()==CARDS);
    show_tap(180,213,570);SCENE(watch_current()==TIMER);
    show_tap(310,136,275);show_tap(310,277,290);
    watch_back();show_wait(430);
    show_swipe(69,177,333,177,285);show_wait(462);
    SCENE(watch_current()==HOME);
    show_swipe(199,466,199,121,317);show_wait(410);
#ifdef WATCH206_MUSIC
    show_tap(332,378,494);
#else
    show_tap(205,378,494);
#endif
    SCENE(watch_current()==PICKER);
    for(int i=0;i<3;i++){show_swipe(122,208,305,208,220);show_wait(310);}
    show_tap(288,435,580);
    SCENE(watch_current()==HOME && watch_face()==1);
    for(int i=0;i<2;i++){model.second++;watch_update(&model);show_wait(1000);}
    alert_show(false);show_wait(693);
    SCENE(alert_active());show_tap(100,444,544);
    SCENE(!alert_active() && lv_mem_test()==LV_RESULT_OK);
    fprintf(out,"%u frames, duration %llu us\n",perf.count,(unsigned long long)(now_us()-perf.gesture_start));
    fclose(out);
    FILE *log=fopen("frames.csv","w");if(!log)return 2;
    csv_header(log);csv_frames(log,0);
    return fclose(log)?3:0;
#undef SCENE
}
