{
    watch_sleep(false);watch_show(INBOX);wait_sim(240);
    if(system_count()){press(190,444);press(301,390);}
    CHECK(system_count()==0);
    fake_wall=1709164800000ULL; // 2024-02-29
    watch_show(POMODORO);wait_sim(240);
    CHECK(!focus_running() && !focus_resting() && focus_remaining()==1500000);
    press(278,416);wait_sim(1200);
    CHECK(focus_running() && focus_remaining()/1000==1498);
    fake_wall+=86400000ULL;
    lv_tick_inc(405000);wait_sim(240);
    CHECK(focus_remaining()/1000==1093 && save("pomodoro.png"));
    press(278,416);
    uint32_t frozen=focus_remaining();
    wait_sim(1300);CHECK(!focus_running() && focus_remaining()==frozen);
    fake_wall+=300000;focus_init();
    CHECK(!focus_running() && focus_remaining()==frozen);
    press(278,416);watch_show(HOME);
    wait_sim(1900);CHECK(focus_running() && focus_remaining()+1900<=frozen);
    fake_wall+=7000;focus_init();
    CHECK(focus_running() && focus_remaining()==frozen-7000);
    watch_sleep(true);lv_tick_inc(frozen);wait_sim(100);
    CHECK(watch_asleep() && system_count()==1 && focus_resting() && !focus_running());
    focus_init();CHECK(focus_resting() && focus_remaining()==300000 && system_count()==1);
    watch_sleep(false);watch_show(POMODORO);wait_sim(240);
    CHECK(save("break.png"));
    press(278,416);CHECK(focus_running() && focus_resting());
    watch_show(HOME);fake_wall+=300000;focus_init();focus_init();
    CHECK(!focus_running() && !focus_resting() && system_count()==2);
    watch_show(POMODORO);wait_sim(240);
    press(278,416);press(106,416);
    CHECK(focus_remaining()==1500000 && !focus_running());
    press(278,416);
    uint32_t raw[6];
    CHECK(svc_read(6,raw,sizeof raw)==sizeof raw);
    raw[1]^=1;
    CHECK(svc_write(6,raw,sizeof raw));focus_init();
    CHECK(!focus_running() && !focus_resting() && focus_remaining()==1500000);
    press(106,416);press(48,46);CHECK(watch_current()!=POMODORO);

    fake_wall=1709164800000ULL;
    watch_show(MONTH_VIEW);wait_sim(250);
    lv_obj_t *page=lv_obj_get_child(lv_screen_active(),0);
    lv_obj_t *title=lv_obj_get_child(page,4);
    lv_obj_t *d29=lv_obj_get_child(page,-4);
    CHECK(!strcmp(lv_label_get_text(title),"2024 年 2 月"));
    CHECK(!strcmp(lv_label_get_text(d29),"29") && !lv_obj_has_flag(d29,LV_OBJ_FLAG_HIDDEN));
    CHECK(lv_obj_get_x(d29)==179 && lv_obj_has_flag(lv_obj_get_child(page,-3),LV_OBJ_FLAG_HIDDEN));
    CHECK(save("calendar.png"));
    press(55,105);press(55,105);
    CHECK(!strcmp(lv_label_get_text(title),"2023 年 12 月"));
    press(352,105);CHECK(!strcmp(lv_label_get_text(title),"2024 年 1 月"));
    press(205,446);CHECK(!strcmp(lv_label_get_text(title),"2024 年 2 月"));
    fake_wall+=86400000ULL;model.minute=(model.minute+1)%60;watch_update(&model);wait_sim(100);
    CHECK(!strcmp(lv_label_get_text(title),"2024 年 3 月"));
    fake_wall=4105123200000ULL; // 2100-02-01, century non-leap
    model.minute=(model.minute+1)%60;watch_update(&model);wait_sim(100);
    CHECK(!strcmp(lv_label_get_text(title),"2100 年 2 月") && lv_obj_has_flag(d29,LV_OBJ_FLAG_HIDDEN));
    watch_sleep(true);fake_wall=1735689600000ULL;watch_sleep(false);wait_sim(200);
    CHECK(!strcmp(lv_label_get_text(lv_obj_get_child(page,4)),"2025 年 1 月"));
    swipe(90,224,32,0);CHECK(watch_current()!=MONTH_VIEW);
}
