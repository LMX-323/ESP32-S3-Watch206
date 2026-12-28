{
    uint32_t inbox_options=system_options();
    CHECK(system_restore((inbox_options|2048u)&~(0x4000u|384u)));
    watch_show(INBOX);wait_sim(100);
    if(system_count()){press(180,444);press(301,390);}
    CHECK(!system_count());
    extern void shell_notify(unsigned kind);
    shell_notify(0);wait_sim(120);
    px=133;py=120;down=true;wait_sim(90);
    system_demo_notice();wait_sim(70);
    down=false;wait_sim(140);
    CHECK(watch_current()==MESSAGE&&system_count()==2&&system_unread()==1);
    lv_obj_t *screen_root=lv_obj_get_child(lv_screen_active(),0);
    lv_obj_t *detail_panel=lv_obj_get_child(screen_root,2);
    CHECK(!strcmp(lv_label_get_text(lv_obj_get_child(detail_panel,1)),"Codex"));
    shell_notify(1);wait_sim(60);press(208,423);
    CHECK(watch_current()==INBOX&&system_count()==2&&system_unread()==2);
    press(182,441);CHECK(watch_current()==CONFIRM&&save("clear-confirm.png"));
    system_demo_notice();press(301,391);
    CHECK(watch_current()==INBOX&&system_count()==1&&system_unread()==1);
    for(int i=0;i<7;i++)system_demo_notice();
    wait_sim(80);CHECK(save("inbox-refresh.png"));
    press(341,43);
    CHECK(watch_current()==INBOX&&system_count()==8);
    lv_obj_t *rows=lv_obj_get_child(screen_root,-2);
    CHECK(lv_obj_get_child_count(rows)==8);
    px=155;py=325;down=true;wait_sim(60);
    for(int i=0;i<4;i++){py-=26;wait_sim(40);}
    int offset=lv_obj_get_scroll_y(rows);
    CHECK(offset>0);
    system_demo_notice();wait_sim(60);
    CHECK(lv_obj_get_child(screen_root,-2)==rows&&lv_obj_get_scroll_y(rows)==offset);
    py-=34;wait_sim(50);CHECK(lv_obj_get_scroll_y(rows)>offset);
    down=false;wait_sim(650);
    CHECK(watch_current()==INBOX&&system_unread()==8&&save("inbox-scroll.png"));
    press(343,44);press(132,118);
    CHECK(watch_current()==MESSAGE&&system_unread()==7);
    for(int i=0;i<8;i++)system_demo_notice();
    press(205,425);
    CHECK(watch_current()==INBOX&&system_count()==8&&system_unread()==8);
    press(181,445);watch_sleep(true);watch_sleep(false);wait_sim(100);
    CHECK(watch_current()==INBOX&&system_count()==8);
    watch_show(HOME);CHECK(system_restore(inbox_options));
    wait_sim(120);
}
