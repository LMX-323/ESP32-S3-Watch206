// The old and new binaries receive exactly the same input and LVGL ticks.
// Read only what their partial flushes have actually committed to the panel.
// Forcing a redraw here could erase a stale strip before we compare it.
static struct {
    FILE *out;
    unsigned index, capture;
    bool failed;
} oracle_run;

static void oracle_sample(const char *scenario,const char *move,int x,int y,bool held,unsigned dt){
    lv_tick_inc(dt);
    if(held || down){
        px=x;py=y;down=held;
        lv_indev_read(mouse);
    }
    lv_timer_handler();

    // Hash RGB words. The simulator expands RGB565 channels injectively.
    uint64_t hash=UINT64_C(14695981039346656037);
    for(int j=0;j<HEIGHT;j++)
        for(int i=0;i<WIDTH;i++)
            hash=(hash^pixels[j][i])*UINT64_C(1099511628211);
    unsigned index=++oracle_run.index;
    fprintf(oracle_run.out,"%u,%s,%u,%s,%u,%d,%d,%u,%u,%016llx\n",index,scenario,
            watch_face(),move,(unsigned)lv_tick_get(),x,y,(unsigned)held,
            (unsigned)watch_current(),(unsigned long long)hash);
    if(index==oracle_run.capture && !save_png("oracle.png",&pixels[0][0],WIDTH))
        oracle_run.failed=true;
}

static void oracle_rest(const char *scenario,const char *name){
    for(int i=0;i<23;i++)oracle_sample(scenario,name,px,py,false,16);
}

static bool oracle_swipe(const char *scenario,unsigned direction,int steps,unsigned period){
    const gesture *g=&route[direction];
    if(watch_current()!=g->from)return false;
    for(int i=0;i<3;i++)oracle_sample(scenario,g->name,g->x,g->y,true,20);
    for(int i=1;i<=steps;i++){
        if(i==steps/2 && !strcmp(scenario,"live")){
            model.minute=(model.minute+1)%60;
            model.steps+=83;model.battery--;
            watch_update(&model);
#ifdef WATCH206_WIRELESS
            wireless_state net={.wifi=direction%2?NET_OFF:NET_UP,.ssid="Watch206 Lab"};
            wireless_publish(&net);
#endif
        }
        oracle_sample(scenario,g->name,g->x+g->dx*i/steps,g->y+g->dy*i/steps,true,period);
    }
    oracle_sample(scenario,g->name,px,py,false,period);
    oracle_rest(scenario,g->name);
    return !watch_asleep() && watch_current()==g->to;
}

// Grab a moving page, pause it, then pull in the opposite direction.
static bool oracle_catch(unsigned direction){
    const gesture *g=&route[direction];
    int s=g->dy<0?-1:1;
    for(int i=0;i<=7;i++)
        oracle_sample("catch",g->name,200,240+s*i*21,true,20);
    oracle_sample("catch",g->name,px,py,false,16);
    for(int i=0;i<3;i++)oracle_sample("catch",g->name,px,py,false,16);
    int y=lv_obj_get_y(root);
    if(!y || abs(y)>=HEIGHT || watch_current()!=HOME)return false;
    for(int i=0;i<4;i++)oracle_sample("catch",g->name,200,250,true,20);
    if(lv_obj_get_y(root)!=y)return false;
    // Newly exposed rows must not reuse the old time, battery or weather.
    model.minute=(model.minute+1)%60;
    model.battery-=3;
    watch_update(&model);
    watch_weather(2,17,true);
    for(int i=1;i<=6;i++)oracle_sample("catch",g->name,200,250-s*i*35,true,20);
    oracle_sample("catch",g->name,px,py,false,16);
    oracle_rest("catch",g->name);
    return watch_current()==HOME && !lv_obj_get_y(root);
}

// Touch IRQs can arrive faster than LVGL refreshes. Change direction,
// invalidate content and interrupt a live gesture between two paints.
static bool oracle_burst(unsigned direction,bool sleep){
    const gesture *g=&route[direction];
    static const int travel[]={0,0,14,29,85,106,173,165,132,128,56,13,0,
                                11,12,86,145,161,179,192,201,209,219,242,263};
    static const unsigned dt[]={5,3,9,17,4,6,21,7};
    int sign=g->dy<0?-1:1;
    for(unsigned i=0;i<sizeof travel/sizeof travel[0];i++){
        if(i==8 || i==16){
            model.minute=(model.minute+1)%60;
            model.battery=i==8?15:86;
            model.steps+=19;
            watch_update(&model);
        }
        oracle_sample("burst",g->name,g->x,g->y+sign*travel[i],true,dt[i%8]);
        if(i==18 && sleep){
            watch_sleep(true);
            oracle_sample("burst","asleep",px,py,false,23);
            watch_sleep(false);
            oracle_rest("burst","woke");
            return watch_current()==HOME && !watch_asleep();
        }
    }
    oracle_sample("burst",g->name,px,py,false,17);
    oracle_rest("burst",g->name);
    return watch_current()==g->to && !watch_asleep();
}

static bool oracle_suite(void){
    lv_timer_pause(lv_indev_get_read_timer(mouse));
#ifdef WATCH206_WIRELESS
    wireless_ui_init();
#endif
    if(!system_restore(system_options()&~(384u|8192u)) || !watch_select_face(4))return false;
    oracle_rest("cold","home");
    static const struct {const char *name;int steps;unsigned dt;} cadence[]={
        {"cold",18,20},{"warm",18,20},{"fast",4,25},{"slow",29,21},{"sparse",6,59},{"live",18,20}
    };
    const unsigned axes[]={4,0,2,6}; // launcher, control, cards, inbox
    for(unsigned j=0;j<sizeof cadence/sizeof cadence[0];j++){
        for(unsigned k=0;k<2;k++){
            unsigned dir=axes[k];
            for(unsigned b=0;b<2;b++)
                if(!oracle_swipe(cadence[j].name,dir+b,cadence[j].steps,cadence[j].dt))return false;
        }
    }
    if(!oracle_catch(4) || !oracle_catch(0))return false;
    for(unsigned i=0;i<2;i++){
        if(!oracle_burst(axes[i],false) || !oracle_burst(axes[i]+1,false) ||
           !oracle_burst(axes[i],true))return false;
    }
    // A lock must not leave a stale cached notification on a partially exposed page.
    notices_connect(true);
    if(!ancs_key('N'))return false;
    oracle_rest("privacy","notice");
    for(int i=0;i<=9;i++)oracle_sample("privacy","inbox",60+24*i,192,true,20);
    notice_lock(true);
    oracle_sample("privacy","locked",px,py,false,16);
    oracle_rest("privacy","locked");
    if(watch_current()!=HOME)return false;
    notice_lock(false);
    for(unsigned face=0;face<6;face++){
        if(!watch_select_face(face))return false;
        oracle_rest("content","home");
        for(unsigned k=0;k<4;k++){
            if(!oracle_swipe("content",axes[k],11,21))return false;
            // Change the parked face so a cached copy must be refreshed.
            model.minute=(model.minute+1)%60;
            model.steps+=79;model.battery-=2;
            watch_update(&model);
            watch_weather(1+k%3,4+face+k,true);
            oracle_rest("content","update");
            if(!oracle_swipe("content",axes[k]+1,11,21))return false;
        }
        if(lv_mem_test()!=LV_RESULT_OK)return false;
    }
    return true;
}

static int motion_oracle(const char *args){
    testing=true;
    fake_wall=1798108117000ULL;
    svc_bind((svc_platform){.wall=utc_ms});
    setup();
    const char *capture=strchr(args,'=');
    if(capture)oracle_run.capture=(unsigned)strtoul(capture+1,NULL,10);
    FILE *out=oracle_run.out=fopen("oracle.csv","w");
    if(!out)return 2;
    fputs("index,scenario,face,gesture,tick_ms,x,y,pressed,page,pixels\n",out);
    bool ok=oracle_suite() && !oracle_run.failed && !ferror(out);
    if(fclose(out))return 3;
    return ok && (!capture || (oracle_run.capture && oracle_run.capture<=oracle_run.index))?0:4;
}
