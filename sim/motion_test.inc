// Desktop-only reference buffer. Re-render at the same tick to check that
// narrow invalidations produce the same pixels as a full-screen repaint.
static uint32_t prior_frame[HEIGHT][WIDTH];
static bool repaint_matches(FILE *out,int step){
    lv_refr_now(NULL);
    memcpy(prior_frame,pixels,sizeof pixels);
    lv_obj_invalidate(lv_screen_active());
    lv_refr_now(NULL);
    if(!memcmp(prior_frame,pixels,sizeof pixels))return true;
    unsigned count=0;
    for(int y=0;y<HEIGHT;y++)for(int x=0;x<WIDTH;x++){
        if(prior_frame[y][x]==pixels[y][x])continue;
        if(!count)fprintf(out,"Step %d first difference (%d,%d) %06x vs %06x\n",
                          step,x,y,prior_frame[y][x],pixels[y][x]);
        ++count;
    }
    fprintf(out,"%u different pixels\n",count);
    return false;
}
static int motion_tests(void){
    FILE *out=fopen("motion.txt","w");if(!out)return 2;
#define MOTION_CHECK(expr) do{if(!(expr)){fprintf(out,"FAIL %d %s page=%d at %d,%d\n", \
    __LINE__,#expr,watch_current(),lv_obj_get_x(root),lv_obj_get_y(root));fclose(out);return 1;}}while(0)
    lv_timer_pause(lv_indev_get_read_timer(mouse));
    watch_select_face(4);
    MOTION_CHECK(landed(HOME));
    const watch_page pages[]={CARDS,INBOX,CONTROL};
    const int dx[]={-140,140,0},dy[]={0,0,140};
    for(int i=0;i<3;i++){
        contact(205,200,true,0);
        contact(205+dx[i],200+dy[i],true,150);
        lv_obj_t *next=lv_obj_get_child(lv_screen_active(),1);
        MOTION_CHECK(next && watch_current()==HOME && lv_obj_get_x(root)==dx[i] && lv_obj_get_y(root)==dy[i]);
        int x=dx[i]?(dx[i]<0?WIDTH:-WIDTH):0;
        MOTION_CHECK(lv_obj_get_x(next)==x+dx[i] && lv_obj_get_y(next)==(dy[i]?dy[i]-HEIGHT:0));
        contact(205+dx[i],200+dy[i],false,90);
        wait_sim(70);lv_obj_update_layout(root);
        int a=lv_obj_get_x(root),b=lv_obj_get_y(root);
        MOTION_CHECK(abs(a)+abs(b)>140);
        contact(205,200,true,0);contact(205,200,true,100);
        MOTION_CHECK(lv_obj_get_x(root)==a && lv_obj_get_y(root)==b);
        contact(205-dx[i],200-dy[i],true,60);
        contact(205-dx[i],200-dy[i],false,10);
        MOTION_CHECK(landed(HOME));
        contact(205,200,true,0);contact(205+dx[i],200+dy[i],true,140);
        contact(205+dx[i],200+dy[i],false,90);
        MOTION_CHECK(landed(pages[i]));
        watch_back();MOTION_CHECK(landed(HOME));
    }
    // A lock mid-gesture must drop even a partially exposed inbox.
    contact(130,192,true,0);contact(300,192,true,100);
    notice_lock(true);contact(300,192,false,10);
    MOTION_CHECK(landed(HOME));notice_lock(false);
    fprintf(out,"PASS joined pages, reversal and privacy\n");

    watch_show(LAUNCHER);MOTION_CHECK(landed(LAUNCHER));
    for(int mode=0;mode<2;mode++){
        MOTION_CHECK(system_restore((system_options()&~8192u)|(mode?8192u:0)));
        wait_sim(350);
        uint32_t grid=pixels[239][205];
        contact(78,100,true,0);contact(78,100,false,80);
        wait_sim(30);
        MOTION_CHECK(watch_current()==ACTIVITY && pixels[239][205]==grid);
        for(int step=0;step<16;step++){
            MOTION_CHECK(repaint_matches(out,step));
            wait_sim(20);
        }
        MOTION_CHECK(!lv_anim_count_running() && !lv_obj_get_x(root));
        watch_back();
        for(int step=0;step<14;step++){
            wait_sim(20);MOTION_CHECK(repaint_matches(out,step+16));
        }
        MOTION_CHECK(landed(LAUNCHER));
    }
    fprintf(out,"PASS icon expand/collapse, partial refresh and saver\n");
    MOTION_CHECK(system_restore(system_options()&~8192u));wait_sim(350);
    // A second quick tap must not start a timer before the button appears.
    contact(205,100,true,0);contact(205,100,false,60);wait_sim(40);
    contact(280,425,true,0);contact(280,425,false,40);wait_sim(350);
    MOTION_CHECK(watch_current()==TIMER && !watch_running());
    watch_back();MOTION_CHECK(landed(LAUNCHER));
    const watch_page icons[]={ACTIVITY,TIMER,CODEX,ALARMS,
#ifdef WATCH206_MUSIC
        MUSIC,
#endif
        STOPWATCH,POMODORO,MONTH_VIEW,PICKER,SETTINGS};
    for(unsigned i=0;i<sizeof icons/sizeof icons[0];i++){
        if(i==9){
            contact(205,410,true,0);contact(205,180,true,120);contact(205,180,false,20);
            MOTION_CHECK(landed(LAUNCHER));
        }
        int x=i==9?205:78+i%3*127,y=100+LV_MIN(i/3,2u)*139;
        contact(x,y,true,0);contact(x,y,false,60);
        for(int step=0;step<15;step++){
            wait_sim(20);MOTION_CHECK(watch_current()==icons[i] && repaint_matches(out,step));
        }
        watch_back();MOTION_CHECK(landed(LAUNCHER) && repaint_matches(out,32));
    }
    watch_back();MOTION_CHECK(landed(HOME));
    fprintf(out,"PASS all launcher icons and double-tap protection\n");
    notices_local(NOTICE_TIMER,0,false);
    watch_show(INBOX);MOTION_CHECK(landed(INBOX));
    contact(120,150,true,0);contact(120,150,false,60);wait_sim(350);
    uint32_t card=pixels[132][105];
    contact(120,150,true,0);contact(120,150,false,60);wait_sim(70);
    MOTION_CHECK(watch_current()==TIMER && pixels[132][105]==card && repaint_matches(out,33));
    wait_sim(340);MOTION_CHECK(lv_obj_get_child_count(lv_screen_active())==2);
    watch_back();wait_sim(340);MOTION_CHECK(watch_current()==LAUNCHER);
    watch_back();MOTION_CHECK(landed(HOME));
    fprintf(out,"PASS notification shortcut and back target\n");
    watch_show(LAUNCHER);MOTION_CHECK(landed(LAUNCHER));
    contact(78,100,true,0);contact(78,100,false,60);wait_sim(90);
    watch_back();wait_sim(20);MOTION_CHECK(repaint_matches(out,30));
    MOTION_CHECK(landed(LAUNCHER));
    contact(78,100,true,0);contact(78,100,false,60);wait_sim(70);
    alert_show(false);wait_sim(340);
    MOTION_CHECK(alert_active() && watch_current()==ACTIVITY && repaint_matches(out,31));
    contact(90,450,true,0);contact(90,450,false,60);wait_sim(340);
    MOTION_CHECK(!alert_active());
    // Catch a completing left-edge back gesture and pull it closed again.
    contact(8,222,true,0);contact(168,222,true,180);contact(168,222,false,90);
    wait_sim(50);lv_obj_update_layout(root);int held=lv_obj_get_x(root);
    MOTION_CHECK(held>160 && held<WIDTH);
    contact(held,222,true,0);contact(held,222,true,80);
    MOTION_CHECK(lv_obj_get_x(root)==held);
    contact(30,222,true,80);contact(30,222,false,90);
    wait_sim(330);MOTION_CHECK(watch_current()==ACTIVITY && !lv_obj_get_x(root));
    watch_back();wait_sim(70);watch_sleep(true);wait_sim(350);watch_sleep(false);
    MOTION_CHECK(landed(HOME) && lv_mem_test()==LV_RESULT_OK);
    fprintf(out,"PASS interrupts, edge takeover and sleep\n");
    fclose(out);return 0;
#undef MOTION_CHECK
}
