{
    watch_sleep(false);watch_show(INBOX);wait_sim(240);
    if(system_count()){press(190,444);press(301,390);}
    CHECK(system_count()==0);
    const uint64_t saturday=1735948800000ULL; // 2025-01-04 00:00
    fake_wall=saturday-2000;
    watch_show(ALARMS);wait_sim(240);
    press(110,138);press(282,116);press(205,341);press(205,341);
    CHECK(save("alarm-editor.png"));
    press(278,416); // weekdays 07:01
    press(110,350);press(120,116);press(120,116);press(278,416); // once 00:00
    CHECK(save("alarms.png"));
    watch_sleep(true);
    fake_wall=saturday;
    wait_sim(2100);
    CHECK(watch_asleep() && system_count()==1);
    alarms_resync();alarms_init();
    CHECK(system_count()==1);
    watch_sleep(false);wait_sim(240);
    CHECK(watch_current()==ALARMS && save("alarm-alert.png"));
    press(208,343);
    watch_show(HOME);fake_wall+=299999;alarms_init();
    CHECK(system_count()==1);
    fake_wall++;wait_sim(50);
    CHECK(system_count()==2);
    watch_show(ALARMS);wait_sim(240);press(198,413);
    fake_wall=saturday+2*86400000ULL+420*60000ULL+59999;
    alarms_resync();CHECK(system_count()==2); // weekend skipped
    fake_wall++;alarms_resync();wait_sim(240);
    CHECK(system_count()==3);
    press(194,414);
    watch_show(HOME);watch_sleep(true);
    fake_wall+=3*86400000ULL;
    alarms_init();alarms_resync();alarms_init();
    CHECK(watch_asleep() && system_count()==4);
    watch_sleep(false);watch_show(ALARMS);wait_sim(240);
    press(194,414);press(330,136);
    fake_wall+=86400000ULL;alarms_resync();
    CHECK(system_count()==4);
    press(330,246);
    uint8_t raw[128];
    size_t bytes=svc_read(5,raw,sizeof raw);
    CHECK(bytes>8 && bytes<=sizeof raw);
    raw[8]^=1;
    CHECK(svc_write(5,raw,bytes));alarms_init();
    fake_wall+=86400000ULL;alarms_resync();CHECK(system_count()==4);
    watch_show(ALARMS);wait_sim(240);
    press(330,246);press(330,246); // rewrite valid disabled defaults
    alarms_init();fake_wall+=86400000ULL;alarms_resync();
    CHECK(system_count()==4);
    press(100,242);press(200,340);press(275,412); // daily 12:30
    fake_wall+=86400000ULL;alarms_resync();wait_sim(240);
    CHECK(system_count()==5);press(197,415);
    fake_wall-=86400000ULL;alarms_resync();
    fake_wall+=86400000ULL;alarms_resync();CHECK(system_count()==5);
    fake_wall+=86400000ULL;alarms_resync();wait_sim(240);
    CHECK(system_count()==6);press(197,415);press(330,246);
    alarms_init();fake_wall+=86400000ULL;alarms_resync();CHECK(system_count()==6);
    press(48,46);CHECK(watch_current()!=ALARMS);
}

