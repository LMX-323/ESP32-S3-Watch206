{
    lv_obj_t *screen=lv_obj_get_child(lv_screen_active(),0);
    uint32_t previous=system_options();
    uint32_t animated=(previous|0x8000u)&~0x2000u;
    CHECK(system_restore(animated));
    watch_show(CONTROL);wait_sim(150);
    px=99;py=135;down=true;wait_sim(70);py=65;wait_sim(80);
    CHECK(watch_current()==CONTROL && lv_obj_get_y(screen)<0);
    CHECK(save("control-drag.png"));
    py=132;wait_sim(60);down=false;wait_sim(200);
    CHECK(watch_current()==CONTROL && system_options()==animated && lv_obj_get_y(screen)==0);
    swipe(99,135,0,-9);
    CHECK(watch_current()==CONTROL && system_options()==animated);
    swipe(99,135,0,-10);
    CHECK(watch_current()==HOME && lv_obj_get_y(screen)==0);
    watch_show(LAUNCHER);wait_sim(100);
    px=150;py=321;down=true;wait_sim(60);py=201;wait_sim(60);px=320;wait_sim(60);
    down=false;wait_sim(550);
    CHECK(watch_current()==LAUNCHER);
    swipe(91,160,25,0);
    CHECK(watch_current()==HOME);
    for(int i=0;i<4;i++){
        px=278;py=196;down=true;wait_sim(50);px=143;wait_sim(50);
        down=false;wait_sim(50);
        CHECK(i==3?watch_current()==HOME:(watch_current()==CARDS && system_card()==(unsigned)i));
    }
    wait_sim(220);
    for(int i=0;i<2;i++){
        CHECK(system_restore(i?(animated|0x2000u):(animated&~0x8000u)));
        watch_show(HOME);wait_sim(120);
        px=180;py=120;down=true;wait_sim(70);py=215;wait_sim(70);
        CHECK(watch_current()==HOME && lv_obj_get_y(screen)==0);
        down=false;wait_sim(70);
        CHECK(watch_current()==CONTROL && lv_obj_get_y(screen)==0);
        flushed=0;wait_sim(320);CHECK(flushed==0);
    }
    watch_show(HOME);CHECK(system_restore(previous));wait_sim(150);
}
