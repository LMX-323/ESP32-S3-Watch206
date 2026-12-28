{
    watch_sleep(false);watch_show(LAUNCHER);wait_sim(240);
    for(int i=0;i<4;i++){swipe(210,394,0,-42);wait_sim(480);}
    CHECK(watch_current()==LAUNCHER && save("daily-apps.png"));
    press(158,415);CHECK(watch_current()==MONTH_VIEW);
    watch_back();CHECK(watch_current()==LAUNCHER);
    watch_show(HOME);wait_sim(220);
}
