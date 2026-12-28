{
    watch_sleep(false);watch_show(TIMER);wait_sim(240);
    CHECK(watch_timer_set(1));
    press(315,281);CHECK(watch_timer_duration()==1);
    press(95,140);press(205,140);press(315,140);
    CHECK(watch_timer_duration()==3662 && watch_seconds()==3662);
    CHECK(save("custom-timer.png"));
    press(280,420);wait_sim(1150);
    CHECK(watch_running() && watch_seconds()==3661);
    press(280,420);int paused_seconds=watch_seconds();
    wait_sim(1200);CHECK(!watch_running() && watch_seconds()==paused_seconds);
    press(280,420);watch_sleep(true);wait_sim(2300);watch_sleep(false);
    CHECK(watch_running() && watch_seconds()<=paused_seconds-2);
    press(110,420);CHECK(!watch_running() && watch_seconds()==3662);
    CHECK(watch_timer_set(86399));press(95,140);CHECK(watch_timer_duration()==86399);
    CHECK(watch_timer_set(1500));
    watch_show(STOPWATCH);wait_sim(240);
    fake_wall=1735689598000ULL;
    press(280,420);CHECK(chrono_running());
    for(unsigned i=1;i<=4;i++){
        wait_sim(1100*i);press(110,420);CHECK(chrono_laps()==i);
    }
    watch_sleep(true);uint32_t sw=chrono_elapsed();wait_sim(2300);
    CHECK(chrono_elapsed()==sw+2300);
    watch_sleep(false);wait_sim(240);press(280,420);sw=chrono_elapsed();
    wait_sim(1500);CHECK(!chrono_running() && chrono_elapsed()==sw);
    CHECK(save("stopwatch.png"));
    watch_show(HOME);fake_wall+=60000;chrono_init();
    CHECK(!chrono_running() && chrono_elapsed()==sw && chrono_laps()==4);
    watch_show(STOPWATCH);wait_sim(240);press(280,420);watch_show(ACTIVITY);
    wait_sim(2010);CHECK(chrono_running() && chrono_elapsed()>=sw+2010);
    fake_wall+=5000;chrono_init();
    CHECK(chrono_running() && chrono_elapsed()==sw+5000 && chrono_laps()==4);
    uint32_t record[10];
    CHECK(svc_read(4,record,sizeof record)==sizeof record);
    record[5]^=1;
    CHECK(svc_write(4,record,sizeof record));chrono_init();
    CHECK(!chrono_running() && !chrono_elapsed() && !chrono_laps());
    watch_show(STOPWATCH);wait_sim(240);press(280,420);press(110,420);
    press(280,420);press(110,420);
    CHECK(!chrono_running() && !chrono_elapsed() && !chrono_laps());
    press(48,46);CHECK(watch_current()!=STOPWATCH);
}
