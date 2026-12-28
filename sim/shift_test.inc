{
    watch_show(HOME);wait_sim(100);
    fake_wall=1735689598000ULL;
    chrono_init();
    watch_show(STOPWATCH);wait_sim(200);
    if(chrono_running())press(280,420);
    press(110,420);press(280,420);
    watch_show(POMODORO);wait_sim(200);
    press(114,419);press(280,419);
    watch_show(HOME);
    wait_sim(1100);
    CHECK(chrono_running() && focus_running());
    uint32_t before_watch=chrono_elapsed(), before_focus=focus_remaining();
    fake_wall+=3600000ULL;
    chrono_checkpoint();focus_checkpoint();
    fake_wall+=5000;
    chrono_init();focus_init();
    CHECK(chrono_elapsed()==before_watch+5000);
    CHECK(focus_remaining()==before_focus-5000);
    watch_show(POMODORO);wait_sim(200);press(114,419);
    watch_show(STOPWATCH);wait_sim(200);press(280,420);press(110,420);
    CHECK(!focus_running() && !chrono_running());
    watch_show(HOME);wait_sim(220);
}
