// Deterministic contacts, an RGB565 reference repaint at the very same tick
// and the production event handlers. Nothing in this file ships on the watch.
#include "motion.h"
static void hit(int x,int y){
    contact(x,y,true,0);contact(x,y,false,65);
}
static bool curve_checks(FILE *out){
    const int durations[]={62,108,118,142,146,195,205,240,246,265,278,304,340};
    const int distances[]={1,7,35,60,224,410,502,1000};
    for(unsigned j=0;j<sizeof durations/sizeof *durations;j++){
        int d=durations[j];
        for(unsigned i=0;i<sizeof distances/sizeof *distances;i++){
            int x=distances[i];
            for(int v=0;v<=3*x;v+=LV_MAX(1,x/5)){
                int last=0;
                for(int t=0;t<=d;t++){
                    int a=motion_sample(0,x,t,d,v);
                    if(a<last || a>x || motion_sample(x,0,t,d,-v)!=x-a){
                        fprintf(out,"non-monotone curve d=%d x=%d tangent=%d t=%d\n",d,x,v,t);
                        return false;
                    }
                    last=a;
                }
                if(last!=x)return false;
            }
        }
    }
    return motion_sample(0,1000,75,300,0)<300 &&
           motion_sample(0,1000,150,300,0)>600 &&
           motion_sample(0,1000,285,300,0)==1000 &&
           motion_sample(0,1000,50,300,1800)>motion_sample(0,1000,50,300,0);
}
static int kinetics_tests(void){
    FILE *out=fopen("kinetics.txt","w");if(!out)return 2;
    int frame=0;
#define REQUIRE(expr) do{if(!(expr)){fprintf(out,"FAIL %d %s page=%d face=%u tick=%u frame=%d\n", \
    __LINE__,#expr,watch_current(),watch_face(),(unsigned)lv_tick_get(),frame); \
    save("failure.png");fclose(out);return 1;}}while(0)
#define VERIFY_FRAME() REQUIRE(repaint_matches(out,++frame))
#define PLAY(n) do{for(int step=0;step<(n);step++){wait_sim(20);VERIFY_FRAME();}}while(0)
    REQUIRE(curve_checks(out));
    lv_timer_pause(lv_indev_get_read_timer(mouse));
    REQUIRE(system_restore(system_options()&~(384u|8192u)));
    REQUIRE(landed(HOME));
    unsigned events=lv_display_get_event_count(lv_display_get_default());
    for(int i=0;i<16;i++){
        // Delete pending raster jobs before the next LVGL refresh.
        REQUIRE(watch_select_face(1) && watch_select_face(3) && watch_select_face(4));
        watch_sleep(true);watch_sleep(false);
        if(!(i%4)){
            wait_sim(50);
            REQUIRE(events==lv_display_get_event_count(lv_display_get_default()));
            REQUIRE(lv_mem_test()==LV_RESULT_OK);
        }
    }
    fprintf(out,"PASS finite curves, cold mount and sleep before first paint\n");fflush(out);

    const watch_page target[]={CONTROL,LAUNCHER,CARDS,INBOX};
    const int dx[]={0,0,-36,36},dy[]={41,-41,0,0};
    for(unsigned face=0;face<6;face++){
        REQUIRE(watch_select_face(face));
        for(unsigned axis=0;axis<4;axis++){
            REQUIRE(landed(HOME));
            lv_obj_t *home=root;
            int x=205-4*dx[axis],y=250-4*dy[axis];
            int u=205+4*dx[axis],v=250+4*dy[axis];
            contact(x,y,true,0);
            for(int i=1;i<=8;i++){
                contact(x+i*dx[axis],y+i*dy[axis],true,20);
                VERIFY_FRAME();
            }
            contact(u,v,false,20);PLAY(14);
            REQUIRE(landed(target[axis]));
            ++model.minute;++model.steps;watch_update(&model);
            wait_sim(40);
            contact(u,v,true,0);
            for(int i=1;i<=8;i++){
                contact(u-i*dx[axis],v-i*dy[axis],true,20);
                VERIFY_FRAME();
            }
            contact(x,y,false,20);PLAY(15);
            REQUIRE(landed(HOME) && root==home && watch_face()==face);
            REQUIRE(lv_mem_test()==LV_RESULT_OK);
        }
        // An independently remounted face must show the same time and data.
        memcpy(prior_frame,pixels,sizeof pixels);
        watch_show(HOME);REQUIRE(landed(HOME));
        REQUIRE(!memcmp(prior_frame,pixels,sizeof pixels));
        fprintf(out,"PASS face %u, all joined pages and direct return\n",face);fflush(out);
    }
    REQUIRE(watch_select_face(4));wait_sim(360);
    contact(320,210,true,0);contact(110,210,true,155);contact(110,210,false,90);
    REQUIRE(landed(CARDS));
    // Small drags exercise the exact boundary where the other rows start
    // moving. Catching the fan several times may not accumulate any inset.
    const int pulls[]={12,13,17,19,20,21,55,104,60,20,15,4,0};
    for(int i=0;i<4;i++){
        int y=99+i*110;
        contact(95,y,true,0);PLAY(4);
        for(unsigned k=0;k<sizeof pulls/sizeof *pulls;k++){
            contact(95+pulls[k],y,true,20);VERIFY_FRAME();
        }
        contact(95,y,false,70);PLAY(14);REQUIRE(landed(CARDS));
    }
    memcpy(prior_frame,pixels,sizeof pixels);
    watch_show(CARDS);REQUIRE(landed(CARDS));
    REQUIRE(!memcmp(prior_frame,pixels,sizeof pixels));
    watch_show(HOME);REQUIRE(landed(HOME));
    fprintf(out,"PASS card stagger, reversal and restored offsets\n");
    watch_data old_time=model;
    model.hour=11;model.minute=59;model.second=0;watch_update(&model);
    REQUIRE(watch_select_face(1));wait_sim(360);
    for(int i=0;i<60;i++){
        if(i%20==0)system_input();
        model.second=i;watch_update(&model);
        if(i)REQUIRE(lv_anim_count_running());
        PLAY(9);
        REQUIRE(!lv_anim_count_running());
    }
    model.hour=12;model.minute=model.second=0;watch_update(&model);
    REQUIRE(lv_anim_count_running());PLAY(9);REQUIRE(!lv_anim_count_running());
    model.hour=8;model.minute=43;model.second=59;watch_update(&model);PLAY(2);
    model.minute=44;model.second=0;watch_update(&model);PLAY(9);
    model.second=1;flushed=frames=0;watch_update(&model);wait_sim(190);
    fprintf(out,"Orbit tick: %u frames, %u pixels\n",frames,flushed);
    REQUIRE(frames>=5 && flushed<372*372 && !lv_anim_count_running());
    VERIFY_FRAME();
    wait_sim(5100);REQUIRE(power_state()==P_IDLE);
    model.second++;watch_update(&model);REQUIRE(!lv_anim_count_running());VERIFY_FRAME();
    system_input();
    model=old_time;watch_update(&model);PLAY(2);
    REQUIRE(watch_select_face(4));wait_sim(360);
    watch_show(PICKER);REQUIRE(landed(PICKER));
    uint64_t prefs=watch_preferences();
    lv_mem_monitor_t initial={0},final={0};
    lv_mem_monitor(&initial);
    for(int j=0;j<6;j++){
        contact(272,200,true,0);
        for(int i=1;i<=10;i++){contact(272-16*i,200,true,20);VERIFY_FRAME();}
        contact(112,200,false,90);PLAY(15);
        REQUIRE(watch_current()==PICKER && !lv_obj_get_x(root) && watch_preferences()==prefs);
        REQUIRE(!lv_anim_count_running() && lv_mem_test()==LV_RESULT_OK);
    }
    lv_mem_monitor(&final);REQUIRE(final.free_size+1024>=initial.free_size);
    hit(45,188);wait_sim(50);hit(45,188);wait_sim(50);hit(286,432);
    PLAY(16);REQUIRE(landed(HOME) && watch_face()==2);
    for(int apply=0;apply<2;apply++){
        prefs=watch_preferences();
        watch_show(PICKER);REQUIRE(landed(PICKER));
        hit(108,443);wait_sim(340);REQUIRE(watch_current()==EDITOR);
        lv_obj_t *row=lv_obj_get_child(root,1);
        hit(151,135);PLAY(9);hit(108,371);PLAY(3);hit(108,371);PLAY(11);
        hit(284,372);PLAY(10);
        REQUIRE(lv_obj_get_child(root,1)==row && watch_preferences()==prefs);
        hit(apply?283:100,438);PLAY(17);
        if(!apply){
            REQUIRE(watch_current()==PICKER && watch_preferences()==prefs);watch_back();
        }else REQUIRE(watch_preferences()!=prefs);
        REQUIRE(landed(HOME));
    }
    REQUIRE(watch_restore(prefs));wait_sim(340);
    fprintf(out,"PASS full minute of hand sweeps, picker loop, rapid Apply\n");fflush(out);

    // Complication, card and tile launches must all return to the exact source.
    hit(316,134);PLAY(16);
    REQUIRE(watch_current()==ENERGY);watch_back();PLAY(14);REQUIRE(landed(HOME));
    REQUIRE(watch_select_face(0));wait_sim(340);
    // Retarget the narrow component meter twice before it lands, then
    // check the shrinking left cap and the static settled state.
    system_input();
    watch_data steps=model;
    model.goal=10000;model.steps=10000;watch_update(&model);PLAY(3);
    model.steps=0;watch_update(&model);PLAY(13);
    REQUIRE(!lv_anim_count_running());
    model.steps=8800;watch_update(&model);PLAY(4);
    REQUIRE(lv_anim_count_running());
    model=steps;watch_update(&model);PLAY(13);
    REQUIRE(!lv_anim_count_running());
    flushed=frames=0;watch_update(&model);wait_sim(100);
    REQUIRE(!flushed && !frames);
    hit(100,275);PLAY(5);REQUIRE(watch_current()==ACTIVITY);
    watch_back();PLAY(13);REQUIRE(landed(HOME));
    watch_show(CARDS);REQUIRE(landed(CARDS));
    hit(186,114);PLAY(17);REQUIRE(watch_current()==ACTIVITY);
    watch_back();PLAY(14);REQUIRE(landed(CARDS));
    watch_back();REQUIRE(landed(HOME));
    watch_show(LAUNCHER);REQUIRE(landed(LAUNCHER));
#ifdef WATCH206_MUSIC
    for(int j=0;j<2;j++){
        int start=j?119:376,dir=j?1:-1;
        contact(206,start,true,0);
        for(int k=1;k<=14;k++){
            contact(206,start+dir*k*16,true,18);VERIFY_FRAME();
        }
        contact(206,start+dir*224,false,36);PLAY(15);
        REQUIRE(landed(LAUNCHER));
    }
#endif
    // The clock and battery stay above the aperture. Their live values
    // can change while either the parent or the child owns the top strip.
    watch_data saved=model;
    hit(78,100);PLAY(5);
    REQUIRE(watch_current()==ACTIVITY);
    model.minute=(model.minute+1)%60;model.battery=73;model.steps=10001;
    watch_update(&model);PLAY(2);
    model.steps=14;watch_update(&model);PLAY(13);
    REQUIRE(landed_depth(ACTIVITY,3));
    memcpy(prior_frame,pixels,sizeof pixels);
    watch_show(ACTIVITY);REQUIRE(landed_depth(ACTIVITY,3));
    REQUIRE(!memcmp(prior_frame,pixels,sizeof pixels));
    watch_back();PLAY(4);model=saved;watch_update(&model);PLAY(11);
    REQUIRE(landed(LAUNCHER));
    memcpy(prior_frame,pixels,sizeof pixels);
    watch_show(LAUNCHER);REQUIRE(landed(LAUNCHER));
    REQUIRE(!memcmp(prior_frame,pixels,sizeof pixels));
    fprintf(out,"PASS live clock, battery and step updates during app transitions\n");
    contact(78,100,true,0);contact(78,100,true,580);
    contact(330,390,true,25);PLAY(6);
    down=false;lv_indev_reset(mouse,NULL);lv_indev_read(mouse);PLAY(16);
    hit(78,100);PLAY(17);REQUIRE(watch_current()==ACTIVITY);
    contact(9,212,true,0);
    for(int i=1;i<=6;i++){contact(9+14*i,212,true,35);VERIFY_FRAME();}
    contact(93,212,false,110);PLAY(10);
    REQUIRE(watch_current()==ACTIVITY && lv_obj_get_x(root)==0);
    contact(204,491,true,0);
    for(int i=1;i<=6;i++){contact(204,491-10*i,true,30);VERIFY_FRAME();}
    contact(204,431,false,100);PLAY(10);
    REQUIRE(watch_current()==ACTIVITY && lv_obj_get_y(root)==0);
    watch_back();REQUIRE(landed(LAUNCHER));watch_back();REQUIRE(landed(HOME));
    fprintf(out,"PASS complication, reversed launch, card and reorder cancellation\n");fflush(out);

    watch_show(TIMER);wait_sim(360);
    REQUIRE(watch_timer_set(3599));hit(312,138);PLAY(9);
    REQUIRE(watch_seconds()==3600 && !watch_running());
    hit(312,279);PLAY(9);REQUIRE(watch_seconds()==3599);
    watch_show(ALARMS);wait_sim(360);
    hit(105,138);wait_sim(350);
    lv_obj_t *editor=lv_obj_get_child(root,3);
    hit(275,109);PLAY(9);hit(104,276);PLAY(9);hit(184,346);PLAY(9);
    REQUIRE(lv_obj_get_child(root,3)==editor && !strcmp(lv_label_get_text(editor),"06:01"));
    hit(114,420);wait_sim(300);REQUIRE(watch_current()==ALARMS);
    lv_obj_t *first=lv_obj_get_child(root,1);
    hit(332,133);PLAY(3);hit(332,133);PLAY(11);
    REQUIRE(lv_obj_get_child(root,1)==first && !lv_anim_count_running());
    watch_show(MONTH_VIEW);wait_sim(370);
    hit(352,103);PLAY(4);hit(57,103);PLAY(12);
    REQUIRE(watch_current()==MONTH_VIEW && !lv_anim_count_running());
    REQUIRE(save("month.png"));
    watch_show(STOPWATCH);wait_sim(360);hit(286,415);wait_sim(210);
    REQUIRE(chrono_running());flushed=frames=0;wait_sim(690);
    fprintf(out,"stopwatch 690 ms: %u pixels\n",flushed);
    REQUIRE(frames>=6 && flushed<2*378*42);hit(106,419);PLAY(12);REQUIRE(save("lap.png"));
    hit(287,417);wait_sim(260);REQUIRE(!chrono_running());
    watch_show(HOME);REQUIRE(landed(HOME));
    fprintf(out,"PASS timer rollover, alarm edit, month reversal, lap recording\n");fflush(out);

    REQUIRE(watch_select_face(4));wait_sim(340);
    lv_obj_t *kept=root;
    contact(203,429,true,0);contact(203,134,true,150);contact(203,134,false,30);
    REQUIRE(landed(LAUNCHER));hit(78,101);wait_sim(340);
    REQUIRE(watch_current()==ACTIVITY);
    ++model.minute;++model.battery;watch_update(&model);
    watch_back();REQUIRE(landed(LAUNCHER));
    contact(198,113,true,0);contact(198,381,true,152);contact(198,381,false,20);
    REQUIRE(landed(HOME) && root==kept);
    memcpy(prior_frame,pixels,sizeof pixels);watch_show(HOME);REQUIRE(landed(HOME));
    REQUIRE(!memcmp(prior_frame,pixels,sizeof pixels));
    for(int i=0;i<3;i++){REQUIRE(ancs_key('N'));PLAY(16);}
    contact(62,210,true,0);contact(325,210,true,170);contact(325,210,false,70);
    REQUIRE(landed(INBOX));
    notice_lock(true);PLAY(3);
    contact(330,230,true,0);contact(104,230,true,125);VERIFY_FRAME();
    REQUIRE(!pixels[339][300]);
    contact(104,230,false,60);REQUIRE(landed(HOME) && mono_clock_y()==203);
    notice_lock(false);PLAY(17);
    notice_lock(true);PLAY(3);REQUIRE(!pixels[339][66] && mono_clock_y()==203);
    notice_lock(false);PLAY(19);REQUIRE(mono_clock_y()==101);
    hit(205,145);PLAY(17);REQUIRE(mono_clock_y()==203);
    REQUIRE(watch_select_face(1));wait_sim(350);
    alert_show(false);PLAY(17);REQUIRE(alert_active());
    hit(90,450);PLAY(14);REQUIRE(!alert_active());
    REQUIRE(watch_select_face(4));wait_sim(350);
    // Use a real one-shot alarm, snooze it on the card sheet, then catch
    // the returning thumb on the full face. A timer queued behind it must
    // retain its own dismissal and leave no strip of the previous prompt.
    watch_show(ALARMS);wait_sim(350);hit(332,130);PLAY(11);
    watch_show(CARDS);wait_sim(350);
    fake_wall+=86400000;alarms_resync();PLAY(17);REQUIRE(alert_active());
    hit(280,371);PLAY(12);REQUIRE(!alert_active() && watch_current()==CARDS);
    watch_show(HOME);REQUIRE(landed(HOME));
    fake_wall+=300000;alarms_resync();PLAY(19);REQUIRE(alert_active());
    contact(69,435,true,0);
    contact(202,435,true,70);VERIFY_FRAME();
    contact(202,435,false,60);PLAY(2);
    contact(156,435,true,0);contact(132,435,true,45);VERIFY_FRAME();
    contact(132,435,false,60);PLAY(13);REQUIRE(alert_active());
    alert_show(false);PLAY(3);
    contact(66,435,true,0);
    for(int i=1;i<=7;i++){contact(66+i*42,435,true,30);VERIFY_FRAME();}
    contact(360,435,false,65);PLAY(34);REQUIRE(alert_active());
    hit(105,445);PLAY(13);REQUIRE(!alert_active() && watch_current()==HOME);
    watch_sleep(true);REQUIRE(watch_asleep());
    alert_show(false);PLAY(20);REQUIRE(alert_active() && !watch_asleep());
    hit(284,424);PLAY(20);
    REQUIRE(!alert_active() && watch_current()==TIMER && watch_running());
    REQUIRE(watch_timer_set(1500));
    watch_show(HOME);REQUIRE(landed(HOME));
    fprintf(out,"PASS alarm sheet, snooze, thumb reversal, queued timer and wake restart\n");
    wait_sim(500);frames=0;wait_sim(500);
    REQUIRE(!frames && !lv_anim_count_running() && lv_mem_test()==LV_RESULT_OK);
    fprintf(out,"PASS reminders, lock and idle. %d partial vs full frame checks\n",frame);
    fclose(out);return 0;
#undef PLAY
#undef VERIFY_FRAME
#undef REQUIRE
}
#ifdef WATCH206_MUSIC
#include "music_view.h"
// One silent WAV in an isolated simulated SD directory exercises the
// player, including hit testing as the toolbar and transport move.
static int player_motion_tests(void){
    FILE *out=fopen("player-motion.txt","w");if(!out)return 2;
#define PLAYER(expr) do{if(!(expr)){fprintf(out,"FAIL %d %s state=%d\n",__LINE__,#expr, \
    music_snapshot().state);save("failure.png");fclose(out);return 1;}}while(0)
    lv_timer_pause(lv_indev_get_read_timer(mouse));
    watch_show(MUSIC);wait_sim(370);
    PLAYER(music_snapshot().count==1);
    hit(181,127);wait_sim(360);
    PLAYER(music_fullscreen() && music_snapshot().state==MUSIC_PLAYING);
    PLAYER(save("controls.png"));
    const int steps[]={16,16,4,16};
    for(unsigned i=0;i<sizeof steps/sizeof *steps;i++){
        hit(188,160);
        unsigned total=0;
        for(int j=0;j<steps[i];j++){
            flushed=0;wait_sim(20);total+=flushed;
            PLAYER(repaint_matches(out,i*20+j));
        }
        fprintf(out,"tray %u: %u pixels\n",i,total);
        if(i==0)PLAYER(total<6*WIDTH*HEIGHT && save("mini.png"));
        PLAYER(music_snapshot().state==MUSIC_PLAYING);
    }
    hit(205,417);wait_sim(300);
    PLAYER(music_snapshot().state==MUSIC_PAUSED);
    contact(145,330,true,0);contact(302,330,true,100);contact(302,330,false,60);
    wait_sim(170);PLAYER(music_snapshot().seeking);
    hit(188,160);wait_sim(90);watch_show(HOME);wait_sim(380);
    PLAYER(watch_current()==HOME && lv_mem_test()==LV_RESULT_OK);
    fprintf(out,"PASS transport, reversal, seeking and teardown\n");
    fclose(out);return 0;
#undef PLAYER
}
#endif
