// Fixed input and ticks for work accounting. No virtual CPU or bus model.
// One row per sample (including samples without a transfer) for paired diffs.
static void count_transfer(lv_event_t *e){
    perf.frame.pixels+=lv_area_get_size(lv_event_get_param(e));
    perf.frame.chunks++;
}
static int slide_work(void){
    testing=true;
    fake_wall=1798108117000ULL;
    svc_bind((svc_platform){.wall=utc_ms});
    setup();
    lv_timer_pause(lv_indev_get_read_timer(mouse));
    wireless_ui_init();
    if(!system_restore(system_options()&~(384u|8192u)) || !watch_select_face(4))return 2;
    lv_draw_unit_t *sw=LV_GLOBAL_DEFAULT()->draw_info.unit_head;
    sw_evaluate=sw->evaluate_cb;
    sw->evaluate_cb=count_draw;
    perf.measuring_work=true;
    lv_display_add_event_cb(lv_display_get_default(),count_transfer,LV_EVENT_FLUSH_START,NULL);
    FILE *in=fopen("cadence.txt","r");
    FILE *out=fopen("work.csv","w");
    if(!in || !out)return 3;
    fputs("run,name,ms,pressed,page,hash,frames,tasks,pixels,chunks,reused,stored,cleared\n",out);
    for(int k=0;k<24;k++){lv_tick_inc(20);lv_timer_handler();}
    int scene,n,number=0;
    while(fscanf(in,"%d %d",&scene,&n)==2){
        if(scene<1 || scene>ROUTES || n<1 || n>120)return 4;
        const gesture *g=&route[scene-1];
        if(watch_current()!=g->from)return 5;
        ++number;
        unsigned elapsed=0;
        for(int step=0;step<n;step++){
            int dt;
            if(fscanf(in,"%d",&dt)!=1 || dt<=0 || dt>200)return 6;
            elapsed+=dt;
            unsigned before=frames;
            perf.frame=(frame_sample){0};
            lv_tick_inc(dt);
            int t=LV_CLAMP(0,(int)elapsed-60,360);
            if(down || elapsed<420){
                px=g->x+t*g->dx/360;
                py=g->y+t*g->dy/360;
                down=elapsed<420;
                lv_indev_read(mouse);
            }
            lv_timer_handler();
            uint64_t hash=UINT64_C(14695981039346656037);
            for(int y=0;y<HEIGHT;y++)
                for(int x=0;x<WIDTH;x++)hash=(hash^pixels[y][x])*UINT64_C(1099511628211);
            const frame_sample *f=&perf.frame;
            fprintf(out,"%d,%s,%u,%d,%d,%016llx,%u,%u,%u,%u,%u,%u,%u\n",
                    number,g->name,elapsed,down,watch_current(),(unsigned long long)hash,
                    frames-before,f->tasks,f->pixels,f->chunks,f->reused_px,f->stored_px,f->cleared_px);
        }
        if(watch_current()!=g->to || down || watch_asleep())return 7;
    }
    int bad=ferror(in) || ferror(out) || !feof(in) || !number;
    fclose(in);
    return fclose(out) || bad?8:0;
}
