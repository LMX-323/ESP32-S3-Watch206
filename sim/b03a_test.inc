{
    watch_data prior=model;
    uint64_t saved_face=watch_preferences();
    watch_show(HOME);
    model=(watch_data){12,24,4,10,28,37,6832,10000,86,72,false,true};
    watch_update(&model);
    CHECK(watch_restore(0xa0064222u)&&watch_face()==2&&watch_slot(0)==3&&watch_slot(1)==0);
    CHECK(watch_select_face(3)&&watch_slot(0)==0&&watch_slot(1)==3);
    CHECK(watch_restore(0xcc064223u)&&watch_face()==3&&watch_slot(1)==3);
    uint64_t migrated=watch_preferences();
    CHECK(migrated>UINT32_MAX && watch_restore(migrated));
    CHECK(!watch_restore(0xcc064203u)&&!watch_restore(0xcc06423fu));
    CHECK(!watch_select_face(6)&&watch_preferences()==migrated);
    bool rejected=true;
    for(int bit=0;bit<64;bit++)if(watch_restore(migrated^(UINT64_C(1)<<bit)))rejected=false;
    CHECK(rejected&&watch_preferences()==migrated);
    const char *names[]={"pulse","orbit","quiet","dusk","mono","terminal"};
    for(unsigned id=0;id<6;id++){
        char path[48];
        CHECK(watch_select_face(id)&&watch_needs_seconds()==(id<2));
        wait_sim(150);
        snprintf(path,sizeof path,"v4-%s.png",names[id]);CHECK(save(path));
        watch_show(PICKER);wait_sim(150);
        snprintf(path,sizeof path,"v4-%s-picker.png",names[id]);CHECK(save(path));
        press(349,45);CHECK(watch_current()==PICKER&&!watch_needs_seconds());
        snprintf(path,sizeof path,"v4-%s-aod.png",names[id]);CHECK(save(path));
        press(204,448);watch_back();
        CHECK(watch_current()==HOME && watch_face()==id);
        model.battery=15;watch_update(&model);wait_sim(150);
        CHECK(!watch_needs_seconds());
        snprintf(path,sizeof path,"v4-%s-low.png",names[id]);CHECK(save(path));
        flushed=0;model.second++;watch_update(&model);wait_sim(90);CHECK(flushed==0);
        model.second--;model.battery=86;watch_update(&model);
        CHECK(watch_needs_seconds()==(id<2));
    }
    model.quota=-1;watch_update(&model);wait_sim(160);
    CHECK(save("v4-unknown.png"));
    model.steps=UINT32_MAX;model.goal=1;watch_update(&model);
    CHECK(watch_select_face(0));wait_sim(160);CHECK(save("v4-long.png"));
    CHECK(watch_select_face(4));
    uint64_t unchanged=watch_preferences();
    watch_show(PICKER);press(102,443);press(100,362);press(291,363);press(103,441);
    CHECK(watch_preferences()==unchanged);
    press(102,443);press(100,362);press(291,363);press(175,144);press(291,441);
    CHECK(watch_face()==4&&watch_slot(0)==1&&watch_slot(1)==0&&watch_needs_seconds());
    uint64_t edited=watch_preferences();
    CHECK(edited!=unchanged && watch_restore(migrated) && watch_restore(edited));
    CHECK(watch_preferences()==edited && watch_slot(0)==1 && watch_needs_seconds());
    model.hour=23;model.minute=59;model.second=59;model.day=31;watch_update(&model);wait_sim(150);
    flushed=0;model.hour=model.minute=model.second=0;model.day=model.month=1;model.weekday=5;
    watch_update(&model);wait_sim(150);CHECK(flushed>0&&save("v4-midnight.png"));
    flushed=0;model.second=1;watch_update(&model);wait_sim(80);CHECK(flushed>0&&flushed<=108);
    CHECK(watch_select_face(5)&&!watch_needs_seconds()&&watch_slot(1)==4);
    model=prior;watch_update(&model);CHECK(watch_restore(saved_face));wait_sim(150);
    CHECK(lv_mem_test()==LV_RESULT_OK);
}
{
    uint64_t before_color=watch_preferences();
    const unsigned variants[]={0,2,3};
    for(int i=0;i<3;i++){
        CHECK(watch_select_face(variants[i]));
        watch_show(PICKER);wait_sim(150);
        memcpy(baseline,pixels,sizeof pixels);
        press(102,443);press(100,362);press(291,441);
        watch_show(PICKER);wait_sim(150);
        unsigned changed_color=0;
        for(int y=87;y<337;y++)for(int x=102;x<308;x++)
            changed_color+=baseline[y][x]!=pixels[y][x];
        CHECK(changed_color>10);
        watch_back();
    }
    CHECK(watch_restore(before_color));
    wait_sim(120);
}
