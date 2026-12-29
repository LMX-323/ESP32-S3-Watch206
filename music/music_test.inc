#include "music.h"
#include "decode.h"
#include <stdlib.h>
// Compare data after random-access seeks to linear decoding, including the
// tail, both directions, and enough Layer III frames to thin the sparse table.
static int music_seek_test(void){
    FILE *in=fopen("long-vbr.mp3","rb");
    if(!in)return 10;
    decoder *d=decode_open(in,true);
    const unsigned cap=44100*442;
    int16_t *ref=malloc(2*cap*sizeof(*ref));
    int status=11;
    if(!d || !ref)goto done;
    unsigned n=0;
    while(n+512<=cap){
        int count=decode_read(d,ref+2*n,512);
        if(count<0)goto done;
        if(!count)break;
        n+=count;
    }
    if(n<44100*440 || n>44100*441)goto done;
    unsigned targets[]={997,3,650,510,11,0,999,500,1000,75,932,121};
    for(unsigned i=0;i<sizeof targets/sizeof targets[0];i++){
        uint64_t pos=0;
        unsigned wanted=targets[i]==1000?n-1:(uint64_t)n*targets[i]/1000;
        int result;
        unsigned turns=0;
        do{result=decode_seek(d,targets[i],&pos);}while(!result && ++turns<1000);
        status=20+i;
        if(result!=1 || pos!=wanted)goto done;
        int16_t block[1024];
        int count=decode_read(d,block,512);
        if(count!=(int)LV_MIN(n-wanted,512) ||
           memcmp(block,ref+2*wanted,2*count*sizeof(*ref))!=0)goto done;
    }
    status=0;
done:
    free(ref);decode_close(d);fclose(in);return status;
}
void ios_dismiss(uint32_t token){(void)token;}
void music_demo_tick(unsigned ms);
void music_demo_realtime(void);
void music_demo_missing(bool removed);
void music_demo_fail_output(bool fail);
unsigned music_demo_volume(void);
uint64_t music_demo_energy(void);
uint64_t music_demo_frames(void);
uint64_t music_demo_last_track(void);
bool music_demo_released(void);
static void music_clock(lv_timer_t *t){
    (void)t;
    music_demo_realtime();
}
static int music_bounds(bool empty){
    music_send(MUSIC_ENTER,0);
    music_info state=music_snapshot();
    bool valid=empty?(state.state==MUSIC_EMPTY && !state.count):
        (state.state==MUSIC_READY && state.limited && state.count==MUSIC_CAP);
    if(valid && !empty){
        watch_show(MUSIC);wait_sim(350);
        for(int i=0;i<28;i++)swipe(200,443,0,-54);
        wait_sim(500);press(190,435);wait_sim(350);
        valid=music_snapshot().index==MUSIC_CAP-1 && music_snapshot().state==MUSIC_INVALID;
        watch_show(HOME);wait_sim(350);
    }
    music_send(MUSIC_LEAVE,0);
    return valid && music_demo_released()?0:3;
}
// Preserve the original nine icon order even when the tenth crosses rows.
static const uint8_t legacy_grid[]={1,15,1,CODEX,TIMER,ACTIVITY,ALARMS,STOPWATCH,
    POMODORO,MONTH_VIEW,PICKER,SETTINGS,ACTIVITY,TIMER,CODEX,ALARMS,STOPWATCH,POMODORO,MONTH_VIEW};
static int music_order_test(bool move){
    wait_sim(400);
    if(move){
        swipe(170,100,0,31);wait_sim(340);
        swipe(110,155,16,0);wait_sim(230);
        swipe(105,235,0,-32);wait_sim(330);
    }
    if(system_volume()!=65 || watch_current()!=HOME)return 16;
    swipe(185,358,0,-35);wait_sim(360);
    if(watch_current()!=LAUNCHER)return 10;
    press(77,110);wait_sim(335);if(watch_current()!=CODEX)return 11;
    watch_back();wait_sim(335);
    if(move){
        px=205;py=235;down=true;wait_sim(700);
        for(int i=0;i<8;i++){py+=28;wait_sim(40);}
        wait_sim(480);down=false;wait_sim(380);
    }else swipe(184,485,0,-38);
    uint8_t saved[19],pos;
    if(svc_read(7,saved,sizeof saved)!=sizeof saved || memcmp(legacy_grid,saved,sizeof saved))return 12;
    if(svc_read(21,&pos,1)!=1 || pos!=9)return 13;
    if(watch_current()!=LAUNCHER)return 14;
    press(205,380);wait_sim(330);
    return watch_current()==MUSIC?0:15;
}
static void stop_press(void){
    px=205;py=421;down=true;wait_sim(650);down=false;wait_sim(300);
}
static int music_tests(void){
#ifdef WATCH206_WIRELESS
    wireless_ui_init();
#endif
    FILE *out=fopen("music-test.txt","w");if(!out)return 2;
#define TF_CHECK(x) do{int pass=!!(x);fprintf(out,"%s %s\n",pass?"PASS":"FAIL",#x);fflush(out);if(!pass){fclose(out);return 1;}}while(0)
#define INFO music_snapshot()
    wait_sim(400);
    music_demo_missing(true);
    swipe(170,360,0,-38);wait_sim(350);
    TF_CHECK(watch_current()==LAUNCHER && save("launcher.png"));
    swipe(205,370,0,-31);wait_sim(330);
    TF_CHECK(watch_current()==LAUNCHER && save("launcher-bottom.png"));
    press(204,375);wait_sim(350);TF_CHECK(watch_current()==SETTINGS);
    watch_back();wait_sim(370);TF_CHECK(watch_current()==LAUNCHER);
    // A pull starting off the top owns the entire contact, even past the limit.
    swipe(145,119,0,44);wait_sim(350);TF_CHECK(watch_current()==LAUNCHER);
    swipe(205,111,0,34);wait_sim(350);TF_CHECK(watch_current()==HOME);
    swipe(180,361,0,-37);wait_sim(350);TF_CHECK(watch_current()==LAUNCHER);
    swipe(145,360,0,-34);wait_sim(300);
    swipe(150,150,0,36);wait_sim(300);TF_CHECK(watch_current()==LAUNCHER);
    press(205,240);wait_sim(350);
    TF_CHECK(watch_current()==MUSIC && INFO.state==MUSIC_NO_CARD && save("no-card.png"));
    music_demo_missing(false);press(198,382);wait_sim(300);
    TF_CHECK(INFO.state==MUSIC_READY && INFO.count==8 && system_volume()==35 && save("library.png"));
    swipe(220,330,0,-32);wait_sim(280);
    TF_CHECK(INFO.state==MUSIC_READY && save("library-bottom.png"));
    press(170,377);wait_sim(300);
    TF_CHECK(INFO.index==6 && INFO.state==MUSIC_PLAYING);
    press(357,81);wait_sim(350);
    TF_CHECK(save("list-restored.png"));
    press(170,377);wait_sim(300);
    TF_CHECK(INFO.index==6 && INFO.serial==1);
    stop_press();press(357,81);wait_sim(350);
    swipe(200,127,0,35);wait_sim(280);
    press(199,121);wait_sim(400);
    fprintf(out,"Opened state %d index %u duration %u\n",INFO.state,INFO.index,INFO.duration);
    TF_CHECK(INFO.state==MUSIC_PLAYING && INFO.index==0 && INFO.duration>=12 && INFO.duration<=13);
    music_demo_tick(4100);wait_sim(250);
    TF_CHECK(INFO.seconds==4 && music_demo_energy()>0 && save("playing.png"));
    press(190,160);wait_sim(300);
    TF_CHECK(INFO.state==MUSIC_PLAYING && save("immersive.png"));
    press(190,160);wait_sim(300);
    press(204,422);wait_sim(260);
    TF_CHECK(INFO.state==MUSIC_PAUSED && save("paused.png"));
    uint64_t f=music_demo_frames();music_demo_tick(2400);
    TF_CHECK(music_demo_frames()==f);
    px=160;py=331;down=true;wait_sim(65);
    for(int i=0;i<6;i++){px+=22;wait_sim(40);}
    TF_CHECK(!INFO.seeking && INFO.seconds==4 && save("drag-preview.png"));
    down=false;wait_sim(250);
    TF_CHECK(INFO.seeking && INFO.position>740 && INFO.position<780 && save("seeking.png"));
    music_demo_tick(0);wait_sim(250);
    TF_CHECK(!INFO.seeking && !INFO.estimate && INFO.seconds==9 && INFO.state==MUSIC_PAUSED && music_demo_frames()==f);
    swipe(290,331,-28,0);music_demo_tick(0);wait_sim(250);
    TF_CHECK(INFO.seconds==3 && INFO.state==MUSIC_PAUSED && music_demo_frames()==f);
    swipe(120,331,1,24);music_demo_tick(0);wait_sim(230);
    TF_CHECK(INFO.seconds==3 && INFO.state==MUSIC_PAUSED && !INFO.seeking);
    press(201,422);music_demo_tick(1150);TF_CHECK(INFO.seconds==4);
    swipe(160,331,23,0);music_demo_tick(0);wait_sim(230);
    TF_CHECK(INFO.state==MUSIC_PLAYING && INFO.seconds==9 && save("seek-play.png"));
    music_info stale=INFO;
    press(339,422);music_demo_tick(1234);
    TF_CHECK(INFO.index==1 && INFO.seconds==1 && INFO.duration==9 && !INFO.estimate);
    music_seek(stale,900);music_demo_tick(0);wait_sim(240);
    TF_CHECK(INFO.index==1 && INFO.seconds==1 && !INFO.seeking);
    swipe(90,331,35,0);music_demo_tick(0);wait_sim(230);
    TF_CHECK(INFO.state==MUSIC_PLAYING && INFO.seconds==7);
    swipe(301,331,-31,0);music_demo_tick(0);wait_sim(230);
    TF_CHECK(INFO.state==MUSIC_PLAYING && INFO.seconds==2);
    press(69,422);TF_CHECK(INFO.index==0);
    press(357,81);wait_sim(380);TF_CHECK(save("active-list.png"));
    press(170,132);wait_sim(350);TF_CHECK(INFO.index==0 && INFO.state==MUSIC_PLAYING);
    press(53,81);TF_CHECK(INFO.repeat==1);
    press(65,422);TF_CHECK(INFO.index==7);
    wait_sim(290);press(205,137);wait_sim(260);
    music_demo_tick(1100);wait_sim(310);
    TF_CHECK(INFO.index==0 && INFO.state==MUSIC_PLAYING && save("immersive-next.png"));
    press(205,137);wait_sim(260);
    press(53,81);wait_sim(180);TF_CHECK(INFO.repeat==2 && save("single.png"));
    press(72,422);music_demo_tick(1100);TF_CHECK(INFO.index==7 && INFO.state==MUSIC_PLAYING);
    press(53,81);music_demo_tick(1100);
    TF_CHECK(INFO.state==MUSIC_END && !INFO.repeat);
    press(336,422);music_demo_tick(300);
    TF_CHECK(INFO.index==0 && INFO.state==MUSIC_PLAYING);
    watch_sleep(true);music_demo_tick(2200);
    TF_CHECK(watch_asleep() && INFO.seconds==2 && !watch_needs_seconds());
    watch_sleep(false);wait_sim(350);
    TF_CHECK(watch_current()==HOME);
    swipe(171,117,0,35);wait_sim(350);
    unsigned bright=system_brightness();
    TF_CHECK(watch_current()==CONTROL && save("control.png"));
    swipe(110,155,16,0);music_demo_tick(100);wait_sim(220);
    TF_CHECK(system_volume()==65 && music_demo_volume()==65 && system_brightness()==bright);
    swipe(365,156,-54,0);music_demo_tick(100);wait_sim(230);
    TF_CHECK(!system_volume() && !music_demo_volume() && save("mute.png"));
    swipe(35,156,54,0);music_demo_tick(100);TF_CHECK(system_volume()==100 && music_demo_volume()==100);
    swipe(315,156,-34,0);music_demo_tick(100);TF_CHECK(system_volume()==35 && music_demo_volume()==35);
    swipe(310,87,-17,0);wait_sim(230);
    TF_CHECK(system_brightness()<bright && system_volume()==35 && save("control-adjusted.png"));
    swipe(105,155,0,-24);wait_sim(350);TF_CHECK(watch_current()==HOME && system_volume()==35);
    swipe(170,360,0,-38);wait_sim(350);press(205,240);wait_sim(350);
    TF_CHECK(watch_current()==MUSIC && INFO.index==0);
    music_send(MUSIC_INTERRUPT,0);TF_CHECK(INFO.state==MUSIC_PAUSED);
    press(202,422);TF_CHECK(INFO.state==MUSIC_PLAYING);
    music_demo_missing(true);music_demo_tick(2300);wait_sim(260);
    TF_CHECK(INFO.state==MUSIC_REMOVED && music_demo_released() && save("removed.png"));
    music_demo_missing(false);press(201,337);wait_sim(350);
    TF_CHECK(INFO.state==MUSIC_READY);
    press(192,315);wait_sim(420);
    TF_CHECK(INFO.state==MUSIC_INVALID && save("invalid.png"));
    press(329,422);TF_CHECK(INFO.index==4 && INFO.state==MUSIC_INVALID);
    press(329,422);TF_CHECK(INFO.index==5 && INFO.state==MUSIC_INVALID);
    music_demo_fail_output(true);press(329,422);TF_CHECK(INFO.state==MUSIC_OUTPUT);
    music_demo_fail_output(false);press(206,422);music_demo_tick(1400);
    TF_CHECK(INFO.state==MUSIC_PLAYING && INFO.index==6 && INFO.seconds==1);
    stop_press();TF_CHECK(INFO.state==MUSIC_READY);
    music_send(MUSIC_SELECT,2);wait_sim(330);
    TF_CHECK(INFO.state==MUSIC_PLAYING && save("long-title.png"));
    stop_press();TF_CHECK(INFO.state==MUSIC_READY);
    edge_test(190,false);wait_sim(300);TF_CHECK(watch_current()==MUSIC);
    edge_test(190,false);wait_sim(300);TF_CHECK(watch_current()==LAUNCHER && music_demo_released());
    press(205,240);wait_sim(300);TF_CHECK(watch_current()==MUSIC);
    swipe(198,499,0,-39);wait_sim(300);
    TF_CHECK(watch_current()==HOME && music_demo_released());
    music_send(MUSIC_ENTER,0);
    unsigned old_generation=INFO.generation;
    music_send(MUSIC_REFRESH,0);
    music_select(old_generation,2);
    TF_CHECK(INFO.state==MUSIC_READY && INFO.generation!=old_generation);
    music_send(MUSIC_SELECT,0);music_seek(INFO,650);music_send(MUSIC_NEXT,0);music_demo_tick(0);
    TF_CHECK(INFO.index==1 && !INFO.seeking && INFO.seconds==0);
    music_send(MUSIC_SELECT,0);music_seek(INFO,700);music_send(MUSIC_INTERRUPT,0);music_demo_tick(0);
    TF_CHECK(INFO.index==0 && !INFO.seeking && INFO.state==MUSIC_PAUSED && INFO.seconds==8);
    music_seek(INFO,500);music_demo_missing(true);music_demo_tick(2300);
    TF_CHECK(INFO.state==MUSIC_REMOVED && music_demo_released());
    music_demo_missing(false);music_send(MUSIC_REFRESH,0);
    music_send(MUSIC_SELECT,0);
    music_demo_tick(14000);
    uint64_t decoded=music_demo_last_track();
    fprintf(out,"MP3 frames including encoder delay/padding %llu\n",(unsigned long long)decoded);
    TF_CHECK(decoded>=44100*12 && decoded<44100*13 && INFO.index==1);
    music_send(MUSIC_STOP,0);
    music_send(MUSIC_SELECT,1);
    music_demo_tick(9200);
    TF_CHECK(music_demo_last_track()==16000*9 && INFO.index==2);
    music_send(MUSIC_STOP,0);
    // Seeking to the midpoint must leave exactly half the PCM frames in a WAV.
    music_send(MUSIC_SELECT,1);music_seek(INFO,500);music_demo_tick(0);music_demo_tick(4650);
    TF_CHECK(music_demo_last_track()==16000*9/2 && INFO.index==2);
    music_send(MUSIC_SELECT,0);music_seek(INFO,750);music_demo_tick(0);music_demo_tick(3200);
    TF_CHECK(music_demo_last_track()==decoded-decoded*750/1000 && INFO.index==1);
    music_send(MUSIC_SELECT,6);music_seek(INFO,500);music_demo_tick(0);
    TF_CHECK(INFO.state==MUSIC_PLAYING && INFO.seconds==1 && !INFO.estimate);
    music_seek(INFO,0);music_demo_tick(0);
    TF_CHECK(INFO.seconds==0 && !INFO.seeking);
    music_send(MUSIC_SELECT,2);music_demo_tick(2100);
    TF_CHECK(music_demo_last_track()==48000*2 && INFO.index==3 && INFO.state==MUSIC_INVALID);
    music_send(MUSIC_SELECT,1);music_demo_tick(9200);
    TF_CHECK(INFO.index==2 && INFO.state==MUSIC_PLAYING);
    music_send(MUSIC_INTERRUPT,0);music_send(MUSIC_LEAVE,0);music_demo_tick(61000);
    TF_CHECK(music_demo_released());
    watch_show(HOME);wait_sim(400);
    // Compare settled home screens after the motion renderer has been initialized.
    watch_show(MUSIC);watch_show(HOME);wait_sim(450);
    TF_CHECK(lv_mem_test()==LV_RESULT_OK && music_demo_released());
    lv_mem_monitor_t before,after;lv_mem_monitor(&before);
    for(int i=0;i<280;i++){
        watch_show(MUSIC);watch_show(HOME);
        if(i%20==0){wait_sim(50);TF_CHECK(lv_mem_test()==LV_RESULT_OK);}
    }
    wait_sim(450);lv_mem_monitor(&after);
    fprintf(out,"560 switches, free %u -> %u, frames %u, pixels %u, PCM %llu, energy %llu\n",
        (unsigned)before.free_size,(unsigned)after.free_size,frames,flushed,
        (unsigned long long)music_demo_frames(),(unsigned long long)music_demo_energy());
    TF_CHECK(lv_mem_test()==LV_RESULT_OK && music_demo_released() && after.free_size+1024>=before.free_size);
    unsigned checkpoint=after.free_size;
    for(int pass=2;pass<=3;pass++){
        for(int i=0;i<280;i++){
            watch_show(MUSIC);watch_show(HOME);
            if(i%20==0)wait_sim(50);
        }
        wait_sim(450);lv_mem_monitor(&after);
        fprintf(out,"%d switches, free %u, frames %u, pixels %u\n",
            pass*560,(unsigned)after.free_size,frames,flushed);
        TF_CHECK(lv_mem_test()==LV_RESULT_OK && music_demo_released() && after.free_size+128>=checkpoint);
    }
    fclose(out);return 0;
#undef INFO
#undef TF_CHECK
}
