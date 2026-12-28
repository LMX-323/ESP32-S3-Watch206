{
    uint32_t saved_design=system_options();
    watch_show(CONTROL);wait_sim(120);
    swipe(360,338,-54,0);
    CHECK(watch_current()==CONTROL && system_brightness()==10);
    CHECK(save("control-min.png"));
    swipe(37,338,58,0);
    CHECK(watch_current()==CONTROL && system_brightness()==100);
    uint32_t unchanged=system_options();
    swipe(99,135,0,-14);
    CHECK(watch_current()==HOME && system_options()==unchanged);
    watch_show(CONTROL);wait_sim(120);press(300,421);
    CHECK(watch_current()==SETTINGS);
    for(unsigned n=1;n<=3;n++){
        press(190,199);
        CHECK(((system_options()>>9)&3)==(((unchanged>>9)&3)+n)%3);
        if(n==1)CHECK(save("settings-next.png"));
    }
    lv_obj_t *page_root=lv_obj_get_child(lv_screen_active(),0);
    lv_obj_t *title_line=lv_obj_get_child(page_root,1);
    CHECK(lv_label_get_long_mode(title_line)==LV_LABEL_LONG_MODE_DOTS);
    lv_label_set_text(title_line,"设置设置设置设置设置设置设置设置设置设置设置设置");
    wait_sim(120);
    CHECK(lv_obj_get_height(title_line)==lv_obj_get_style_text_font(title_line,0)->line_height);
    CHECK(strstr(lv_label_get_text(title_line),"...")!=NULL);
    CHECK(save("settings-long.png"));
    flushed=0;wait_sim(1100);CHECK(flushed==0);
    watch_show(HOME);
    CHECK(system_restore(saved_design));
    wait_sim(120);
}
