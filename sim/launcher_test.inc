// Use the real LVGL hit test and gesture dispatch with deterministic samples.
// Check rendered object positions, not the controller's internal displacement.
extern void alert_show(bool ringing);
// A separate clip for visual inspection. Intentional pauses between contacts
// do not belong in the single-swipe benchmark's frame-rate statistics.
static void catch_trace(lv_indev_t *dev,lv_indev_data_t *p){
    int t=(int)((now_us()-perf.gesture_start)/1000);
    if(t<300){
        py=420-48*LV_CLAMP(0,t-60,150)/150;
        down=t<210; // short drag, release and catch the rebound
    }else if(t<650){
        py=380-204*LV_CLAMP(0,t-390,170)/170;
        down=t<560; // flick open
    }else{
        py=150+140*LV_CLAMP(0,t-775,120)/120;
        down=t<895; // grab the moving pages and reverse
        if(!down)lv_timer_pause(lv_indev_get_read_timer(dev));
    }
    px=197;
    pointer(dev,p);
}
static void advance_clock(uint64_t end){
    while(now_us()<end){
        unsigned delay=poll_delay(lv_timer_handler());
        perf.virtual_us+=delay?LV_MIN(delay,16u)*1000:10;
    }
}
static int run_catch_trace(void){
    advance_clock(now_us()+400000);
    reset_frames();
    perf.gesture_start=now_us();perf.scene=5;
    lv_indev_set_read_cb(mouse,catch_trace);
    lv_timer_resume(lv_indev_get_read_timer(mouse));
    lv_indev_read(mouse);
    advance_clock(perf.gesture_start+1300000);
    FILE *out=fopen("frames.csv","w");if(!out)return 2;
    csv_header(out);csv_frames(out,0);
    if(fclose(out))return 3;
    return perf.count && watch_current()==HOME && !lv_obj_get_y(root) && !down?0:4;
}
// Measure the first icon through the real touch path, separately from the
// swipe that opens the grid. Keep the finger-down pause out of the CSV.
static int run_icon_trace(bool close){
    watch_show(LAUNCHER);
    advance_clock(now_us()+400000);
    px=78;py=100;down=true;lv_indev_read(mouse);
    advance_clock(now_us()+90000);
    reset_frames();perf.gesture_start=now_us();perf.scene=SCENE_OPEN_APP;
    bool capture=capture_apps;
    if(close)capture_apps=false;
    down=false;lv_indev_read(mouse);
    advance_clock(perf.gesture_start+500000);
    if(close){
        if(watch_current()!=ACTIVITY)return 4;
        reset_frames();perf.gesture_start=now_us();perf.scene=SCENE_CLOSE_APP;
        capture_apps=capture;watch_back();
        advance_clock(perf.gesture_start+500000);
    }
    FILE *out=fopen("frames.csv","w");if(!out)return 2;
    csv_header(out);csv_frames(out,0);
    if(fclose(out))return 3;
    return perf.count && watch_current()==(close?LAUNCHER:ACTIVITY) &&
           !lv_obj_get_x(root) && !lv_obj_get_y(root)?0:4;
}
static void contact(int x,int y,bool held,unsigned delay){
    wait_sim(delay);
    px=x;py=y;down=held;
    lv_indev_read(mouse);
    lv_obj_update_layout(lv_screen_active());
}
static bool joined_at(int position){
    lv_obj_t *screen=lv_screen_active();
    lv_obj_update_layout(screen);
    if(lv_obj_get_child_count(screen)!=3)return false;
    lv_obj_t *home=lv_obj_get_child(screen,0);
    lv_obj_t *apps=lv_obj_get_child(screen,1);
    return !lv_obj_has_flag(home,LV_OBJ_FLAG_HIDDEN) &&
           !lv_obj_has_flag(apps,LV_OBJ_FLAG_HIDDEN) &&
           lv_obj_get_y(home)==-position && lv_obj_get_y(apps)==HEIGHT-position;
}
static int displacement(void){
    lv_obj_update_layout(lv_screen_active());
    return (watch_current()==HOME?0:HEIGHT)-lv_obj_get_y(root);
}
static bool landed_depth(watch_page page,unsigned depth){
    wait_sim(360);
    lv_obj_update_layout(lv_screen_active());
    return watch_current()==page && !lv_obj_get_y(root) && !lv_obj_get_x(root) &&
           lv_obj_get_child_count(lv_screen_active())==depth;
}
static bool landed(watch_page page){
    return landed_depth(page,page==HOME?1u:2u);
}
static int launcher_tests(void){
    FILE *out=fopen("launcher.txt","w");if(!out)return 2;
#define EXPECT(test) do{bool ok=(test);fprintf(out,"%s %d %s\n",ok?"PASS":"FAIL",__LINE__,#test);fflush(out);if(!ok){ \
    fprintf(out,"page=%d root=(%d,%d) children=%u input=(%d,%d,%d)\n",watch_current(),lv_obj_get_x(root),lv_obj_get_y(root), \
            lv_obj_get_child_count(lv_screen_active()),px,py,down);fclose(out);return __LINE__;}}while(0)
    lv_timer_pause(lv_indev_get_read_timer(mouse));
    watch_select_face(4);
    EXPECT(landed(HOME));
    contact(197,491,true,0);
    contact(197,484,true,20);
    EXPECT(!lv_obj_get_y(root));
    for(int d=15;d<=240;d+=15){
        contact(197,491-d,true,20);
        EXPECT(joined_at(d));
    }
    contact(197,427,true,50);
    EXPECT(joined_at(64));
    contact(197,427,false,100);
    wait_sim(70);
    int pos=displacement();
    EXPECT(pos>0 && pos<64 && joined_at(pos));
    EXPECT(landed(HOME));

    // Same distance. Holding, flicking, then catching a flick over a grid icon.
    contact(197,410,true,0);
    contact(197,340,true,40);
    contact(197,340,false,120);
    EXPECT(landed(HOME));
    contact(197,410,true,0);
    contact(197,340,true,40);
    contact(197,340,false,20);
    wait_sim(110);
    pos=displacement();
    EXPECT(pos>150 && pos<HEIGHT && joined_at(pos));
    int icon=HEIGHT-pos+100;
    contact(78,icon,true,0);
    contact(78,icon,true,110);
    EXPECT(joined_at(pos));
    contact(78,icon+45,true,20);
    EXPECT(joined_at(pos-45));
    contact(78,icon+45,false,10);
    EXPECT(landed(HOME));

    // Grab the return animation on the face and reverse it into an opening.
    contact(200,380,true,0);
    contact(200,280,true,180);
    contact(200,280,false,100);
    wait_sim(50);
    pos=displacement();
    EXPECT(pos>0 && pos<100 && joined_at(pos));
    contact(200,360,true,0);
    contact(200,360,true,100);
    EXPECT(joined_at(pos));
    contact(200,170,true,80);
    EXPECT(joined_at(pos+190));
    contact(200,170,false,20);
    EXPECT(landed(LAUNCHER));

#ifdef WATCH206_MUSIC
    // A down drag starting away from the top must scroll the grid, not close it.
    contact(200,400,true,0);contact(200,180,true,120);contact(200,180,false,10);
    EXPECT(landed(LAUNCHER));
    contact(200,100,true,0);contact(200,390,true,120);
    EXPECT(lv_obj_get_y(root)==0);
    contact(200,390,false,10);
    EXPECT(landed(LAUNCHER));
#endif
    contact(200,100,true,0);contact(200,310,true,120);
    EXPECT(joined_at(HEIGHT-210));
    contact(200,310,false,10);wait_sim(60);
    pos=displacement();
    EXPECT(pos>0 && pos<HEIGHT-210 && joined_at(pos));
    contact(200,380,true,0);contact(200,270,true,40);
    EXPECT(joined_at(pos+110));
    contact(200,270,false,10);
    EXPECT(landed(LAUNCHER));
    contact(78,100,true,0);contact(78,100,false,60);wait_sim(350);
    EXPECT(watch_current()==ACTIVITY);
    watch_back();EXPECT(landed(LAUNCHER));
    contact(200,100,true,0);contact(200,330,true,120);contact(200,330,false,20);
    EXPECT(landed(HOME));

    // Capture loss, external navigation and sleep must release both pages.
    contact(190,470,true,0);contact(190,210,true,100);
    down=false;lv_indev_reset(mouse,NULL);
    EXPECT(landed(HOME));
    contact(190,470,true,0);contact(190,210,true,100);contact(190,210,false,20);
    wait_sim(50);watch_back();
    EXPECT(landed(HOME));
    contact(190,470,true,0);contact(190,210,true,100);
    watch_sleep(true);contact(190,210,false,10);watch_sleep(false);
    EXPECT(landed(HOME));

    // Reverse twice during the same transition without ever landing.
    contact(190,470,true,0);contact(190,240,true,150);contact(190,240,false,10);
    wait_sim(50);pos=displacement();
    EXPECT(pos>230 && joined_at(pos));
    contact(80,140,true,0);contact(80,250,true,50);contact(80,250,false,10);
    wait_sim(40);
    EXPECT(displacement()<pos-110 && joined_at(displacement()));
    pos=displacement();
    contact(80,300,true,0);contact(80,190,true,50);
    EXPECT(joined_at(pos+110));
    contact(80,190,false,10);
    EXPECT(landed(LAUNCHER));
    watch_back();EXPECT(landed(HOME));

    for(unsigned face=0;face<6;face++){
        EXPECT(watch_select_face(face));wait_sim(400);
        contact(197,491,true,0);contact(197,421,true,40);contact(197,421,false,20);
        EXPECT(landed(LAUNCHER));
        contact(192,121,true,0);contact(192,349,true,140);contact(192,349,false,20);
        EXPECT(landed(HOME));
    }
    contact(190,470,true,0);contact(190,210,true,100);contact(190,210,false,20);
    wait_sim(50);alert_show(false);
    EXPECT(landed(HOME) && alert_active());
    contact(90,450,true,0);contact(90,450,false,60);wait_sim(480);
    EXPECT(!alert_active() && landed(HOME));
    EXPECT(lv_mem_test()==LV_RESULT_OK);
    fclose(out);return 0;
#undef EXPECT
}
