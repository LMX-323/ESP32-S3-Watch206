// Run against the same panel brightness callback as the interactive preview.
static int refresh_tests(void){
    FILE *out=fopen("refresh.txt","w");if(!out)return 2;
#define VERIFY(expr) do{if(!(expr)){fprintf(out,"FAIL %d %s\n",__LINE__,#expr);fclose(out);return 1;}}while(0)
    model.demo=false;
    watch_bind_brightness(preview_brightness);
    setup();
    wireless_ui_init();
    watch_show(CONTROL);wait_sim(550);
    VERIFY(watch_current()==CONTROL && panel_level==100);
    px=320;py=84;down=true;wait_sim(80);
    for(int i=1;i<=20;i++){
        unsigned old=panel_level;
        frames=flushed=0;
        px=320-12*i;wait_sim(80);
        fprintf(out,"brightness=%u frames=%u pixels=%u\n",panel_level,frames,flushed);
        VERIFY(panel_level<old && panel_level==system_brightness());
        VERIFY(frames==1 && flushed>0 && flushed<WIDTH*HEIGHT/4);
    }
    down=false;wait_sim(120);
    uint32_t original=pixels[84][90],dim=preview_pixels()[84*WIDTH+90];
    VERIFY(dim>0 && dim<original && pixels[84][90]==original);
    watch_sleep(true);wait_sim(100);VERIFY(panel_level==0);
    watch_sleep(false);wait_sim(450);VERIFY(panel_level==system_brightness());

    watch_show(CONTROL);wait_sim(550);
    wireless_state state={.wifi=NET_UP,.ssid="Watch206-Laboratory-Network"};
    wireless_publish(&state);wait_sim(350);
    frames=0;wait_sim(180);
    VERIFY(frames==0); // The long name holds still for the first 600 ms.
    wait_sim(1000);
    fprintf(out,"marquee frames=%u\n",frames);
    VERIFY(frames>0 && frames<40);

    state.mq=(mq_view){.mode=MQ_WIFI,.phase=MQ_ONLINE,.prompt={.token=1,.kind=MQ_NOTIFY}};
    for(int i=0;i<18;i++)strcat(state.mq.prompt.message,"Notification line\n");
    wireless_publish(&state);wait_sim(150);
    watch_show(CODEX);wait_sim(500);press(200,351);wait_sim(400);
    lv_point_t pt={140,261};
    lv_obj_t *body=lv_indev_search_obj(root,&pt);
    VERIFY(body && lv_obj_get_scroll_bottom(body)>0 && lv_obj_get_scroll_y(body)==0);
    swipe(pt.x,pt.y,0,-20);wait_sim(400);
    VERIFY(watch_current()==CODEX && lv_obj_is_valid(body) && lv_obj_get_scroll_y(body)>0);
    fprintf(out,"message scroll=%d\n",lv_obj_get_scroll_y(body));
    VERIFY(lv_mem_test()==LV_RESULT_OK);
    fclose(out);return 0;
#undef VERIFY
}
