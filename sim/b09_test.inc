extern lv_obj_t *root;
extern bool alert_active(void);
extern int mono_clock_y(void);
static void edge_test(int distance,bool fast){
    px=19;py=210;down=true;wait_sim(90);
    px+=distance;wait_sim(fast?40:170);
    down=false;wait_sim(290);
}
// Measure the rasterized foreground, independent of LVGL object dimensions.
typedef struct {int x,y,w,h;} ink_bounds;
static ink_bounds visible_ink(const char *name,int x1,int y1,int x2,int y2){
    int left=x2,right=x1,top=y2,bottom=y1;
    int bg=(pixels[y1][x1]>>8)&255;
    for(int y=y1;y<=y2;y++)for(int x=x1;x<=x2;x++){
        if(abs((int)((pixels[y][x]>>8)&255)-bg)<40)continue;
        left=LV_MIN(left,x);right=LV_MAX(right,x);
        top=LV_MIN(top,y);bottom=LV_MAX(bottom,y);
    }
    FILE *f=fopen("alignment.csv","a");
    if(f){
        fprintf(f,"%s,%d,%d,%d,%d\n",name,left,right,top,bottom);
        fclose(f);
    }
    // Double the center coordinate to retain half-pixel precision.
    return (ink_bounds){left+right,top+bottom,right-left+1,bottom-top+1};
}
static bool radios_aligned(void){
    ink_bounds wifi=visible_ink("bar_wifi",224,20,262,52);
    ink_bounds bt=visible_ink("bar_bt",263,20,295,52);
    return bt.x-wifi.x==68 && wifi.h>=19 && bt.h==wifi.h && abs(wifi.y-bt.y)<=2 && abs(wifi.y-73)<=2;
}
static bool status_inset(void){
    ink_bounds clock=visible_ink("bar_clock",0,0,180,46);
    ink_bounds battery=visible_ink("bar_battery",295,0,WIDTH-1,46);
    int left=(clock.x-clock.w+1)/2,right=(battery.x+battery.w-1)/2;
    return left>=64 && clock.w>=40 && right<WIDTH-64 && battery.w==45 &&
           battery.h==22 && battery.y==63 && abs(clock.y-battery.y)<=4;
}
static bool control_colors(unsigned enabled){
    if(pixels[86][100]!=0xffffff)return false;
    for(int i=0;i<4;i++){
        uint32_t bg=pixels[160+i/2*184][50+i%2*190];
        // RGB565 expansion of SKY and PANEL at full brightness.
        if(bg!=((enabled&(1u<<i))?0x83ceff:0x182020))return false;
    }
    return true;
}
static bool metrics_aligned(void){
    ink_bounds walk=visible_ink("steps",41,411,78,467);
    ink_bounds steps=visible_ink("first_digit",81,411,101,467);
    ink_bounds weather=visible_ink("weather",251,411,293,467);
    ink_bounds temp=visible_ink("temperature",295,411,379,467);
    return walk.h>0 && steps.h>0 && weather.h>0 && temp.h>0 &&
           abs(walk.y-steps.y)<=2 && abs(weather.y-temp.y)<=2 && abs(walk.y-weather.y)<=2;
}
static bool tiles_aligned(void){
    const char *names[]={"tile_wifi","tile_bt","tile_dnd","tile_power"};
    bool aligned=true;
    for(int i=0;i<4;i++){
        int x=107+i%2*190,y=213+i/2*184;
        ink_bounds content=visible_ink(names[i],x-78,y-66,x+77,y+65);
        ink_bounds icon=visible_ink("icon",x-33,y-63,x+32,y-6+i/2*12);
        if(icon.h!=(i<2?40:42) || abs(icon.x-(2*x-1))>1 ||
           abs(content.x-(2*x-1))>2 || abs(content.y-(2*y-1))>2 || content.h<(i<2?94:74))aligned=false;
    }
    return aligned;
}
static int center_colon(void){
    int lo=502,hi=0,top=502,bottom=0;
    int left=WIDTH,right=0;
    int group=0;bool prior=false;
    for(int x=0;x<410;x++){
      bool lit=false;
      for(int y=187;y<310;y++){
        if(pixels[y][x]<0x808080)continue;
        if(!prior && !lit)group++;
        lit=true;
        if(group==3){
            lo=LV_MIN(lo,y);hi=LV_MAX(hi,y);
            left=LV_MIN(left,x);right=LV_MAX(right,x);
        }
        else {top=LV_MIN(top,y);bottom=LV_MAX(bottom,y);}
    }
      prior=lit;
    }
    return group==5 && hi>lo && bottom>top && abs((hi+lo)-(top+bottom))<=2 &&
           abs((left+right)-(WIDTH-1))<=2;
}
static int centered_battery(void){
    int l=40,r=-1,t=48,b=25;
    for(int y=26;y<48;y++)for(int x=0;x<40;x++){
        if((x<4 || x>35) && (y<30 || y>43))continue;
        if(pixels[y][301+x]<0x454545){l=LV_MIN(l,x);r=LV_MAX(r,x);t=LV_MIN(t,y);b=LV_MAX(b,y);}
    }
    if(l>r || abs(l+r-39)>2 || abs(t+b-73)>2)return 0;
    return 1;
}
static uint32_t reading_pixels(void){
    uint32_t sum=0;
    for(int y=113;y<453;y++)for(int x=32;x<371;x++)
        sum=(sum<<5)-sum+pixels[y][x];
    return sum;
}
// Record actual LVGL positions rather than duplicating the easing function.
static bool popup_trace(void){
    for(int i=0;i<300 && !alert_active();i++)wait_sim(10);
    if(!alert_active())return false;
    lv_obj_t *page=lv_obj_get_child(lv_screen_active(),-1);
    lv_obj_t *panel=lv_obj_get_child(lv_obj_get_child(page,-1),0);
    if(!panel)return false;
    FILE *trace=fopen("popup-motion.csv","w");
    if(!trace)return false;
    fprintf(trace,"tick_ms,panel_top_px\n");
    int last=502,lowest=502,turns=0,direction=-1;
    for(int ms=0;ms<=360;ms+=10){
        lv_obj_update_layout(page);
        int y=lv_obj_get_y(panel);
        fprintf(trace,"%d,%d\n",ms,y);
        if(y!=last){
            int next=y>last?1:-1;
            if(next!=direction)turns++;
            direction=next;
        }
        if(y<lowest)lowest=y;
        last=y;
        wait_sim(10);
    }
    fclose(trace);
    return turns==1 && lowest==315 && last==326;
}
static int mono_tests(void){
    FILE *out=fopen("mono-test.txt","w");if(!out)return 2;
#define VERIFY(x) do{int pass=!!(x);fprintf(out,"%s %s\n",pass?"PASS":"FAIL",#x);fflush(out);if(!pass){fclose(out);return 1;}}while(0)
    FILE *layout=fopen("alignment.csv","w");VERIFY(layout!=NULL);
    fprintf(layout,"element,left,right,top,bottom\n");fclose(layout);
    wait_sim(400);
    VERIFY(watch_face()==4 && system_count()==0 && save("startup.png"));
    VERIFY(radios_aligned());VERIFY(metrics_aligned());
    watch_data original=model;
    model.month=12;model.day=26;model.weekday=6;model.goal=model.steps=0;model.demo=false;model.battery=100;
    watch_connection(false,NULL);watch_update(&model);wait_sim(110);VERIFY(save("board-layout.png"));VERIFY(metrics_aligned());
    watch_show(INBOX);wait_sim(350);
    VERIFY(!system_count() && save("inbox-empty.png") && status_inset());
    watch_show(HOME);wait_sim(350);
    model=original;model.day=26;model.weekday=6;
    watch_update(&model);watch_weather(1,8,true);wait_sim(110);VERIFY(save("reference.png"));VERIFY(metrics_aligned());
    model.steps=88888;watch_update(&model);wait_sim(110);VERIFY(metrics_aligned() && save("steps-wide.png"));
    model.steps=original.steps;watch_update(&model);
    watch_weather(2,-12,true);wait_sim(100);VERIFY(save("cloud.png"));VERIFY(metrics_aligned());
    watch_weather(3,26,true);wait_sim(100);VERIFY(save("rain.png"));VERIFY(metrics_aligned());
    watch_weather(1,8,true);
    model=original;watch_update(&model);watch_weather(0,0,false);watch_connection(false,"Watch206");wait_sim(110);
    ancs_key('N');wait_sim(360);ancs_key('N');wait_sim(360);
    VERIFY(save("stack.png"));
    press(201,145);wait_sim(400);VERIFY(save("mono.png"));
    const int clock_cases[]={0,1028,1111,2359};
    for(unsigned i=0;i<4;i++){
        model.hour=clock_cases[i]/100;model.minute=clock_cases[i]%100;
        watch_update(&model);wait_sim(100);
        char name[30];snprintf(name,sizeof name,"mono-%04d.png",clock_cases[i]);
        VERIFY(save(name) && center_colon());
    }
    model.hour=10;model.minute=28;watch_update(&model);
    watch_connection(true,"Watch206 test network");watch_connection(false,NULL);wait_sim(90);
    VERIFY(save("wifi-only.png"));
    watch_connection(true,NULL);watch_connection(false,"Watch206");wait_sim(80);
    int centered=0;
    for(unsigned i=0;i<=100;i++){
        model.battery=i;watch_update(&model);wait_sim(60);
        if(centered_battery())centered++;else fprintf(out,"off-center %u\n",i);
        if(i==7 || i==15 || i==16 || i==100){char f[32];snprintf(f,sizeof f,"battery%u.png",i);VERIFY(save(f));}
    }
    VERIFY(centered==101);
    wait_sim(3300);
    uint32_t original_options=system_options();
    VERIFY(system_restore(original_options|8192u));
    model.battery=86;watch_update(&model);wait_sim(90);VERIFY(save("saver.png"));
    model.battery=15;watch_update(&model);wait_sim(3300);VERIFY(save("low-saver.png"));
    model.battery=86;watch_update(&model);VERIFY(system_restore(original_options));
    swipe(80,195,40,0);wait_sim(340);VERIFY(watch_current()==INBOX);
    edge_test(136,false);VERIFY(watch_current()==INBOX);
    edge_test(137,false);VERIFY(watch_current()==HOME);
    watch_show(LAUNCHER);edge_test(61,true);VERIFY(watch_current()==LAUNCHER);
    edge_test(62,true);VERIFY(watch_current()==HOME);
    swipe(300,200,-34,0);wait_sim(350);VERIFY(watch_current()==CARDS && save("cards.png"));
    press(200,208);VERIFY(watch_current()==TIMER);
    swipe(20,200,30,0);VERIFY(watch_current()==TIMER);
    swipe(19,200,30,0);wait_sim(250);VERIFY(watch_current()==CARDS);
    watch_back();VERIFY(watch_current()==HOME);
    swipe(203,360,0,-40);wait_sim(350);VERIFY(watch_current()==LAUNCHER && save("apps.png"));
    press(320,396);wait_sim(350);VERIFY(watch_current()==SETTINGS && save("settings.png"));
    press(139,245);press(120,110);VERIFY(((system_options()>>7)&3)==1);
    watch_sleep(true);watch_sleep(false);VERIFY(watch_current()==HOME);
    swipe(209,90,0,39);wait_sim(350);VERIFY(watch_current()==CONTROL && save("controls.png"));
    VERIFY(status_inset() && control_colors(3));
    VERIFY(tiles_aligned());
    watch_connection(false,NULL);wait_sim(350);VERIFY(tiles_aligned());
    watch_connection(false,"Watch206-long-device-name");wait_sim(750);VERIFY(tiles_aligned());
    watch_connection(false,"Watch206");wait_sim(350);VERIFY(tiles_aligned());
    watch_connection(true,"Studio");wait_sim(350);VERIFY(tiles_aligned() && save("wifi-connected.png"));
    watch_connection(true,NULL);wait_sim(350);VERIFY(tiles_aligned());
    press(95,218);wait_sim(350);VERIFY(tiles_aligned() && save("wifi-off.png"));
    VERIFY(control_colors(2));
    press(95,218);wait_sim(350);VERIFY(tiles_aligned());
    uint32_t before_tiles=system_options();
    press(106,390);press(295,390);wait_sim(320);VERIFY(tiles_aligned() && save("controls-on.png"));
    VERIFY(control_colors(15));
    press(106,390);press(295,390);wait_sim(320);VERIFY(tiles_aligned() && system_options()==before_tiles);
    unsigned b=system_brightness();press(80,85);VERIFY(b==system_brightness());
    swipe(235,82,-20,0);VERIFY(system_brightness()<b);
    watch_back();ancs_key('N');wait_sim(420);press(165,307);wait_sim(330);
    VERIFY(watch_current()==INBOX && save("inbox.png"));
    unsigned count=system_count();
    px=70;py=164;down=true;wait_sim(100);px=255;wait_sim(90);
    down=false;wait_sim(190);VERIFY(system_count()==count);
    swipe(70,164,31,0);VERIFY(system_count()==count-1);
    press(362,72);ancs_key('N');wait_sim(120);press(362,72);VERIFY(system_count()==1);
    watch_show(TIMER);watch_timer_set(86399);press(275,425);wait_sim(320);
    VERIFY(watch_running() && save("timer-hours.png"));
    ink_bounds hours=visible_ink("timer_hours",0,112,WIDTH-1,290);
    VERIFY(hours.w>320 && hours.w<=WIDTH-40 && abs(hours.x-(WIDTH-1))<=4 && abs(hours.y-335)<=4);
    watch_timer_set(2);press(275,425);VERIFY(watch_running());
    watch_show(CARDS);VERIFY(popup_trace());VERIFY(save("popup.png") && !watch_running());
    swipe(202,490,0,-32);wait_sim(240);VERIFY(alert_active() && watch_current()==CARDS);
    swipe(110,462,0,-24);wait_sim(330);VERIFY(alert_active() && watch_current()==CARDS);
    press(277,447);wait_sim(350);VERIFY(watch_running() && watch_current()==CARDS);
    watch_sleep(true);wait_sim(2500);VERIFY(!watch_asleep() && save("full.png"));
    press(100,424);wait_sim(550);VERIFY(watch_current()==HOME);
    // Expire while asleep, restore the full prompt twice, then start immediately.
    watch_show(TIMER);wait_sim(350);watch_timer_set(3);press(275,425);
    watch_sleep(true);wait_sim(3600);VERIFY(alert_active() && !watch_asleep());
    watch_sleep(true);watch_sleep(false);wait_sim(500);VERIFY(alert_active());
    press(279,424);VERIFY(watch_running() && save("timer-transition.png"));
    wait_sim(420);VERIFY(!alert_active() && watch_current()==TIMER && save("timer-running.png"));
    wait_sim(3000);VERIFY(!alert_active() && !watch_seconds() && save("timer-ended.png"));
    press(277,425);watch_show(CARDS);wait_sim(3350);
    VERIFY(alert_active());press(201,128);VERIFY(watch_current()==CARDS && alert_active());
    watch_sleep(true);watch_sleep(false);wait_sim(360);
    VERIFY(watch_current()==CARDS && alert_active());press(115,451);wait_sim(250);
    VERIFY(!alert_active() && !watch_running());
    fake_wall=1735689600000ULL;
    watch_show(ALARMS);wait_sim(350);press(332,130);
    watch_show(CARDS);fake_wall+=7*3600000ULL;alarms_resync();wait_sim(330);VERIFY(alert_active() && save("alarm.png"));
    swipe(290,378,0,-19);wait_sim(320);VERIFY(alert_active() && watch_current()==CARDS);
    press(299,374);wait_sim(300);watch_show(HOME);
    fake_wall+=300000;alarms_resync();wait_sim(510);VERIFY(alert_active() && save("alarm-full.png"));
    swipe(63,435,28,0);wait_sim(250);VERIFY(alert_active() && save("alarm-reset.png"));
    swipe(63,435,47,0);wait_sim(520);VERIFY(watch_current()==HOME);
    VERIFY(!alert_active());
    watch_show(SETTINGS);wait_sim(340);press(145,437);
    for(int i=4;i<7;i++)press(150,112+i*57);
    watch_back();watch_show(CARDS);wait_sim(350);
    swipe(220,400,0,-53);wait_sim(300);VERIFY(save("seven.png") && system_card()==3);
    swipe(220,90,0,53);wait_sim(300);VERIFY(system_card()==0);
    px=120;py=104;down=true;wait_sim(650);py=468;wait_sim(1450);down=false;wait_sim(350);
    VERIFY(system_card()==3);
    press(200,435);VERIFY(watch_current()==ACTIVITY);
    watch_back();VERIFY(watch_current()==CARDS && system_card()==3);
    watch_show(LAUNCHER);wait_sim(400);
    px=327;py=117;down=true;wait_sim(630);px=74;wait_sim(300);down=false;wait_sim(100);
    press(74,120);VERIFY(watch_current()==CODEX);
    watch_show(SETTINGS);wait_sim(310);press(145,437);
    for(int i=0;i<7;i++)press(150,112+i*57);
    watch_back();watch_show(CARDS);wait_sim(340);VERIFY(save("hidden.png"));
    press(200,334);VERIFY(watch_current()==SETTINGS);
    for(int i=0;i<7;i++)press(150,112+i*57);
    watch_back();VERIFY(watch_current()==CARDS);
    watch_show(HOME);
    uint32_t old=system_options();
    VERIFY(system_restore((old|0x4000|0x2000)&~0x8000u));
    VERIFY((system_options()&0xe000)==0xa000);
    VERIFY(system_restore(old));
    watch_show(TIMER);wait_sim(320);ancs_key('N');wait_sim(220);
    VERIFY(save("banner.png"));swipe(135,121,0,22);wait_sim(320);VERIFY(watch_current()==TIMER);
    press(135,121);VERIFY(watch_current()==INBOX);
    watch_back();VERIFY(watch_current()==TIMER);
    model.battery=16;watch_update(&model);model.battery=15;watch_update(&model);
    ancs_key('N');wait_sim(310);VERIFY(save("low-first.png"));
    model.battery=13;watch_update(&model);wait_sim(3100);VERIFY(save("message-next.png"));
    press(140,110);VERIFY(watch_current()==INBOX);
    watch_show(HOME);model.battery=86;watch_update(&model);
    press(205,130);wait_sim(350);
    system_input();watch_weather(1,8,true);wait_sim(300);VERIFY(save("weather.png"));
    watch_weather(0,0,false);wait_sim(100);VERIFY(save("expired.png"));
    for(unsigned i=0;i<6;i++){VERIFY(watch_select_face(i));wait_sim(100);char f[24];snprintf(f,sizeof f,"face-%u.png",i);VERIFY(save(f));}
    VERIFY(watch_select_face(4));watch_show(HOME);wait_sim(380);
    ancs_key('Y');wait_sim(400);press(130,295);wait_sim(380);
    VERIFY(watch_current()==INBOX && notice_at(0)->read);
    unsigned reading=notice_at(0)->id;
    swipe(212,340,0,-18);wait_sim(900);
    uint32_t before=reading_pixels();VERIFY(save("reading.png"));
    ancs_key('N');wait_sim(450);
    VERIFY(save("reading-pushed.png") && reading_pixels()==before && notices_find(reading)->read && !notice_at(0)->read);
    press(216,75);wait_sim(750);VERIFY(!notice_at(0)->read && reading_pixels()!=before);
    press(365,75);wait_sim(3100);VERIFY(system_count()>0);
    press(365,75);press(365,75);VERIFY(!system_count() && watch_current()==INBOX && save("empty.png"));
    watch_back();ancs_key('N');wait_sim(360);VERIFY(save("single.png"));
    press(170,142);wait_sim(360);uint32_t daily=reading_pixels();
    press(170,190);watch_sleep(true);watch_sleep(false);wait_sim(380);
    VERIFY(reading_pixels()==daily && system_unread()==1);
    ancs_key('U');wait_sim(360);VERIFY(reading_pixels()==daily);
    ancs_key('N');wait_sim(370);VERIFY(reading_pixels()!=daily);
    notice_lock(true);wait_sim(150);VERIFY(reading_pixels()==daily);
    notice_lock(false);wait_sim(380);
    watch_show(LAUNCHER);wait_sim(320);press(323,405);wait_sim(350);press(131,245);wait_sim(350);
    edge_test(137,false);VERIFY(watch_current()==SETTINGS);
    edge_test(137,false);VERIFY(watch_current()==LAUNCHER);
    watch_show(PICKER);wait_sim(320);press(336,65);wait_sim(340);edge_test(137,false);
    VERIFY(watch_current()==PICKER);edge_test(137,false);VERIFY(watch_current()==LAUNCHER);
    watch_show(ALARMS);wait_sim(350);press(105,135);wait_sim(350);
    edge_test(137,false);VERIFY(watch_current()==ALARMS);
    edge_test(137,false);VERIFY(watch_current()==LAUNCHER);
    // A pending timer must retain its original presentation across an alarm.
    watch_show(ALARMS);wait_sim(320);press(326,130);watch_show(TIMER);wait_sim(330);
    watch_timer_set(2);press(267,427);watch_show(HOME);wait_sim(2400);VERIFY(alert_active());
    swipe(202,490,0,-32);wait_sim(200);VERIFY(alert_active());
    fake_wall+=86400000;alarms_resync();wait_sim(490);VERIFY(alert_active() && save("overlap-alarm.png"));
    swipe(62,435,47,0);wait_sim(900);VERIFY(alert_active() && save("overlap-timer.png"));
    press(108,451);wait_sim(270);VERIFY(!alert_active() && watch_current()==HOME);
    watch_show(CONTROL);wait_sim(350);uint32_t radio_before=system_options();
    px=298;py=213;down=true;wait_sim(600);down=false;wait_sim(300);
    VERIFY(watch_current()==SETTINGS && system_options()==radio_before);
    edge_test(137,false);VERIFY(watch_current()==CONTROL);
    watch_connection(true,"Watch206-Station-with-a-long-SSID");wait_sim(1300);
    VERIFY(save("network.png") && tiles_aligned());wait_sim(550);VERIFY(tiles_aligned());
    watch_connection(true,NULL);wait_sim(310);
    watch_show(HOME);wait_sim(400);
    for(int i=0;i<15;i++){
        watch_show(LAUNCHER);watch_show(SETTINGS);watch_back();watch_back();
        watch_show(CARDS);watch_show(CODEX);watch_back();watch_back();
        watch_show(INBOX);watch_back();
    }
    wait_sim(400);VERIFY(watch_current()==HOME && lv_mem_test()==LV_RESULT_OK);
    unsigned retained=system_count();
    swipe(85,233,33,0);wait_sim(330);VERIFY(watch_current()==INBOX);
    swipe(325,147,-32,0);wait_sim(220);VERIFY(watch_current()==HOME && system_count()==retained);
    swipe(85,233,33,0);wait_sim(330);VERIFY(watch_current()==INBOX);
    swipe(190,481,0,-24);wait_sim(340);VERIFY(watch_current()==INBOX);
    swipe(190,482,0,-13);wait_sim(340);VERIFY(watch_current()==INBOX);
    px=205;py=492;down=true;wait_sim(60);py-=134;wait_sim(100);
    VERIFY(lv_obj_get_y(root)==-134 && save("home-pull.png"));
    py=490;wait_sim(60);down=false;wait_sim(360);VERIFY(watch_current()==INBOX && !lv_obj_get_y(root));
    swipe(202,482,0,-14);wait_sim(220);VERIFY(watch_current()==HOME && system_count()==retained);
    swipe(202,96,0,37);wait_sim(330);VERIFY(watch_current()==CONTROL);
    swipe(110,390,0,-37);wait_sim(330);VERIFY(watch_current()==HOME);
    watch_show(CONTROL);wait_sim(330);
    swipe(202,491,0,-37);wait_sim(220);VERIFY(watch_current()==HOME);
    swipe(320,190,-32,0);wait_sim(330);VERIFY(watch_current()==CARDS);
    swipe(75,195,33,0);wait_sim(220);VERIFY(watch_current()==HOME);
    watch_show(CARDS);wait_sim(330);
    swipe(202,483,0,-30);wait_sim(220);VERIFY(watch_current()==HOME);
    swipe(197,491,0,-39);wait_sim(330);VERIFY(watch_current()==LAUNCHER);
    swipe(192,121,0,38);wait_sim(220);VERIFY(watch_current()==HOME);
    watch_show(LAUNCHER);wait_sim(330);
    swipe(202,491,0,-37);wait_sim(220);VERIFY(watch_current()==HOME);
    watch_show(LAUNCHER);wait_sim(330);watch_show(SETTINGS);wait_sim(340);
    press(131,245);wait_sim(350);swipe(158,24,0,32);wait_sim(330);VERIFY(watch_current()==SETTINGS);
    swipe(203,490,0,-32);wait_sim(260);VERIFY(watch_current()==HOME);
    const watch_page pages[]={ACTIVITY,TIMER,CODEX,PICKER,EDITOR,ENERGY,STOPWATCH,ALARMS,POMODORO,MONTH_VIEW};
    for(unsigned i=0;i<sizeof(pages)/sizeof(*pages);i++){
        watch_show(pages[i]);wait_sim(360);VERIFY(watch_current()==pages[i]);
        swipe(196,492,0,-22);wait_sim(260);VERIFY(watch_current()==HOME);
    }
    watch_show(CONTROL);wait_sim(350);
    unsigned light=system_brightness();
    swipe(90,87,2,-11);wait_sim(330);VERIFY(watch_current()==CONTROL && light==system_brightness());
    swipe(110,230,0,-24);wait_sim(250);VERIFY(watch_current()==HOME && light==system_brightness());
    watch_show(INBOX);wait_sim(350);
    unsigned prior=system_count();
    px=240;py=152;down=true;wait_sim(70);px=100;wait_sim(80);px=399;wait_sim(80);down=false;wait_sim(330);
    VERIFY(watch_current()==INBOX && prior==system_count() && !lv_obj_get_x(root));
    watch_show(CARDS);wait_sim(330);
    swipe(220,391,0,-32);wait_sim(300);unsigned index=system_card();
    swipe(125,250,22,7);wait_sim(310);VERIFY(watch_current()==HOME);
    watch_show(CARDS);wait_sim(340);VERIFY(index==system_card());
    watch_show(HOME);wait_sim(330);
    FILE *motion=fopen("home-motion.csv","w");VERIFY(motion!=NULL);
    fprintf(motion,"saver,phase,ms,clock_y,root_y\n");
    uint32_t base=system_options();
    for(int mode=0;mode<2;mode++){
        VERIFY(system_restore((base&~8192u)|(mode?8192u:0)));
        wait_sim(400);
        if(mono_clock_y()<150){press(205,132);wait_sim(380);}
        VERIFY(mono_clock_y()==203);
        ancs_key('N');
        for(int step=0;step<2;step++){
            if(step){px=201;py=146;down=true;wait_sim(80);down=false;}
            int last=mono_clock_y();bool monotone=true;
            for(int t=0;t<=400;t+=10){
                int y=mono_clock_y();
                if(step?y<last:y>last)monotone=false;
                fprintf(motion,"%d,%s,%d,%d,%d\n",mode,step?"hide":"show",t,y,lv_obj_get_y(root));
                last=y;wait_sim(10);
            }
            VERIFY(monotone && last==(step?203:101));
        }
        watch_show(SETTINGS);wait_sim(350);
        px=210;py=490;down=true;wait_sim(70);py=415;wait_sim(100);down=false;
        VERIFY(lv_obj_get_y(root)==-75);
        for(int t=0;t<=360;t+=10){
            fprintf(motion,"%d,cancel,%d,,%d\n",mode,t,lv_obj_get_y(root));wait_sim(10);
        }
        VERIFY(!lv_obj_get_y(root) && watch_current()==SETTINGS);
        swipe(210,490,0,-28);wait_sim(270);VERIFY(watch_current()==HOME);
    }
    fclose(motion);VERIFY(system_restore(base));
    VERIFY(svc_save_preferences(STORE_OPTIONS));
    VERIFY(lv_mem_test()==LV_RESULT_OK);
    fclose(out);return 0;
#undef VERIFY
}
