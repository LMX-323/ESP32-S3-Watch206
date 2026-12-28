#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <windowsx.h>
#include <stdio.h>
#include <string.h>
#include "lvgl.h"
#include "src/libs/lodepng/lodepng.h"
#include "watch.h"
#include "bridge.h"
#include "chrono.h"
#include "alarms.h"
#include "focus.h"
#include "ancs.h"
#if defined(WATCH206_MUSIC) && defined(WATCH206_WIRELESS)
#include "wireless.h"
#endif
enum { WIDTH=410, HEIGHT=502 };
static HWND window;
static uint32_t pixels[HEIGHT][WIDTH];
static unsigned flushed, frames;
static uint16_t draw[40*WIDTH];
static int px,py;
static bool down;
static bool clock_dirty;
static unsigned recorded[8],hits;
static void record_event(unsigned event,unsigned value){
    (void)value;
    if(event<8)recorded[event]++;
}
static void count_event(unsigned mask){if(mask&EVENT_TIMER)hits++;}
static void display_power(void){
    static unsigned shown=~0u;
    unsigned state=power_state()|(power_locked(1)<<4)|(power_aod_enabled()<<5)|(power_charging()<<6);
    if(state==shown)return;
    shown=state;
    const wchar_t *names[]={L"活跃",L"静止",L"息屏",L"节电",L"充电",L"AOD"};
    wchar_t title[128];
    swprintf(title,128,L"Watch 206 v9.2.2-B13 / 离线演示 / %ls%ls%ls%ls",names[power_state()],
        power_locked(1)?L" / 锁":L"",power_aod_enabled()?L" / O":L"",
        power_charging() && watch_asleep()?L" / 充电":L"");
    SetWindowTextW(window,title);
}
static watch_data model={12,24,4,10,28,37,6832,10000,86,72,false,true};
#include "debug.h"
static void flush(lv_display_t *d,const lv_area_t *a,uint8_t *raw){
    flushed+=(unsigned)lv_area_get_size(a);
    uint16_t *p=(uint16_t *)raw;
    for(int y=a->y1;y<=a->y2;y++){
        for(int x=a->x1;x<=a->x2;x++){
            unsigned v=*p++;
            pixels[y][x]=(((v>>11)*255/31)<<16)|((((v>>5)&63)*255/63)<<8)|((v&31)*255/31);
        }
    }
    if(window && lv_display_flush_is_last(d))InvalidateRect(window,NULL,FALSE);
    if(lv_display_flush_is_last(d))++frames;
    dbg_flush((unsigned)lv_area_get_size(a),lv_display_flush_is_last(d));
    lv_display_flush_ready(d);
}
static void pointer(lv_indev_t *i,lv_indev_data_t *d){
    (void)i;d->point.x=px;d->point.y=py;
    d->state=down?LV_INDEV_STATE_PRESSED:LV_INDEV_STATE_RELEASED;
}
static void setup(void){
    lv_init();
    lv_display_t *d=lv_display_create(WIDTH,HEIGHT);
    lv_display_set_color_format(d,LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(d,draw,NULL,sizeof(draw),LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(d,flush);
    lv_display_add_event_cb(d,dbg_frame,LV_EVENT_REFR_START,NULL);
    lv_indev_t *i=lv_indev_create();
    lv_indev_set_type(i,LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(i,pointer);
    watch_init(&model);
    demo_send();
}
static void sample_clock(void){
    SYSTEMTIME t;
    GetLocalTime(&t);
    model.month=t.wMonth;model.day=t.wDay;model.weekday=t.wDayOfWeek;
    model.hour=t.wHour;model.minute=t.wMinute;model.second=t.wSecond;
    dbg_clock(&model);
}
static LRESULT CALLBACK proc(HWND h,UINT m,WPARAM w,LPARAM l){
    switch(m){
    case WM_TIMECHANGE:clock_dirty=true;alarms_resync();bridge_refresh();return 0;
    case WM_POWERBROADCAST:
        if(w==PBT_APMRESUMEAUTOMATIC){clock_dirty=true;alarms_resync();bridge_refresh();}
        return TRUE;
    case WM_PAINT:{
        PAINTSTRUCT ps;
        HDC dc=BeginPaint(h,&ps);
        BITMAPINFO bi={0};
        bi.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        bi.bmiHeader.biWidth=WIDTH;bi.bmiHeader.biHeight=-HEIGHT;
        bi.bmiHeader.biPlanes=1;bi.bmiHeader.biBitCount=32;
        SetDIBitsToDevice(dc,0,0,WIDTH,HEIGHT,0,0,0,HEIGHT,pixels,&bi,DIB_RGB_COLORS);
        dbg_paint(dc);
        EndPaint(h,&ps);return 0;
    }
    case WM_LBUTTONDOWN:case WM_LBUTTONUP:case WM_MOUSEMOVE:
        if(m==WM_LBUTTONDOWN||down)system_input();
        if(watch_asleep()){
            if(m==WM_LBUTTONDOWN){sample_clock();watch_update(&model);watch_sleep(false);}
            return 0;
        }
        if(dbg.preview && !down)return 0;
        px=GET_X_LPARAM(l);py=GET_Y_LPARAM(l);
        if(m==WM_LBUTTONDOWN){SetCapture(h);down=true;lv_timer_resume(lv_indev_get_read_timer(lv_indev_get_next(NULL)));}
        if(m==WM_LBUTTONUP){down=false;ReleaseCapture();}
        if(m!=WM_MOUSEMOVE || down)dbg_touch(px,py,down);
        if(m!=WM_MOUSEMOVE)lv_indev_read(lv_indev_get_next(NULL));
        return 0;
    case WM_CAPTURECHANGED:
        if(down){
            down=false;
            lv_indev_reset(lv_indev_get_next(NULL),NULL);
        }
        lv_timer_pause(lv_indev_get_read_timer(lv_indev_get_next(NULL)));return 0;
    case WM_SYSKEYDOWN:
        if(w!=VK_F10 || !dbg.on || (l&(1L<<29)))return DefWindowProcW(h,m,w,l);
        // F10 is normally a system key.
    case WM_KEYDOWN:
        if(l&(1L<<30))return 0;
        system_input();
        if(dbg_key(w,&model))return 0;
        if(w=='J')watch_show(POMODORO);
        if(w=='M')watch_show(MONTH_VIEW);
        if(w=='R')watch_show(ALARMS);
        if(w=='W')watch_show(STOPWATCH);
        if(w=='G')power_charge(!power_charging());
        if(w=='O')power_aod(!power_aod_enabled());
        if(w=='L'){if(power_locked(1))power_unlock(1);else power_lock(1,30000);}
        ancs_key(w);
        if(w=='I')watch_show(INBOX);
        if(w=='P')watch_show(CONTROL);
        if(w=='T')watch_show(SETTINGS);
        if(w=='K')watch_show(CARDS);
        if(w==VK_SPACE){sample_clock();watch_update(&model);watch_sleep(!watch_asleep());return 0;}
        if(w==VK_ESCAPE||w==VK_BACK)watch_back();
        if(w=='F')watch_show(PICKER);
        if(w=='A')watch_show(LAUNCHER);
        if(w>='1'&&w<='4')watch_show((watch_page)(w-'1'));
        demo_key(w);
        if(w=='S')model.steps=(model.steps+500)%12500;
        
        watch_update(&model);return 0;
    case WM_DESTROY:PostQuitMessage(0);return 0;
    }
    return DefWindowProcW(h,m,w,l);
}
static void wait_sim(unsigned ms){
    for(unsigned t=0;t<ms;t+=10){lv_tick_inc(10);lv_timer_handler();}
}
static void press(int x,int y){
    px=x;py=y;down=true;wait_sim(100);down=false;wait_sim(120);
}
static void hold_face(void){
    px=185;py=124;down=true;wait_sim(700);down=false;wait_sim(160);
}
static void swipe(int x,int y,int dx,int dy){
    px=x;py=y;down=true;wait_sim(60);
    for(int i=1;i<=6;i++){px=x+i*dx;py=y+i*dy;wait_sim(40);}
    down=false;wait_sim(150);
}
static bool write_pref(const wchar_t *path,const void *word,size_t size){
    FILE *f=_wfopen(path,L"wb");
    if(!f)return false;
    bool ok=fwrite(word,size,1,f)==1;
    return fclose(f)==0 && ok;
}
static bool save_pref(const wchar_t *path,uint64_t word){
    return write_pref(path,&word,sizeof word);
}
static bool save_options(const wchar_t *path,uint32_t word){
    return write_pref(path,&word,sizeof word);
}
static bool load_word(const wchar_t *path,bool options){
    FILE *f=_wfopen(path,L"rb");
    if(!f)return false;
    uint64_t value=0;
    size_t n=fread(&value,1,sizeof value,f);
    bool valid=fgetc(f)==EOF && !ferror(f);
    fclose(f);
    if(!valid)return false;
    if(options)return n==4 && system_restore((uint32_t)value);
    if(n==4)return watch_restore((uint32_t)value);
    return n==8 && (value>>32)!=0 && watch_restore(value);
}
static bool load_pref(const wchar_t *path){return load_word(path,false);}
static wchar_t directory[MAX_PATH]=L".";
static uint64_t fake_wall;
static bool testing;
static uint64_t utc_ms(void){
    if(testing)return fake_wall;
    FILETIME f;GetSystemTimeAsFileTime(&f);
    return (((uint64_t)f.dwHighDateTime<<32)|f.dwLowDateTime)/10000-11644473600000ULL;
}
static uint64_t civil_ms(void){
    SYSTEMTIME local;FILETIME file;
    GetLocalTime(&local);
    if(!SystemTimeToFileTime(&local,&file))return 0;
    return (((uint64_t)file.dwHighDateTime<<32)|file.dwLowDateTime)/10000-11644473600000ULL;
}
static uint64_t uptime_ms(void){return GetTickCount64();}
static void pref_path(wchar_t *path,unsigned key,unsigned version){
    if(key<=STORE_OPTIONS)
        swprintf(path,MAX_PATH,L"%ls\\Watch206-%ls-v%u.pref",directory,key==STORE_FACE?L"face":L"options",version);
    else swprintf(path,MAX_PATH,L"%ls\\Watch206-svc-%u.pref",directory,key);
}
static size_t read_slot(unsigned key,void *dst,size_t cap){
    if(!directory[0])return 0;
    wchar_t path[MAX_PATH];pref_path(path,key,4);
    if(key<=STORE_OPTIONS && GetFileAttributesW(path)==INVALID_FILE_ATTRIBUTES && GetLastError()==ERROR_FILE_NOT_FOUND)
        pref_path(path,key,3);
    FILE *file=_wfopen(path,L"rb");
    if(!file)return 0;
    size_t n=fread(dst,1,cap,file);
    bool valid=fgetc(file)==EOF && !ferror(file);
    fclose(file);
    return valid?n:0;
}
static bool write_slot(unsigned key,const void *src,size_t n){
    if(!directory[0])return false;
    wchar_t path[MAX_PATH],tmp[MAX_PATH];
    pref_path(path,key,4);wcscpy(tmp,path);wcscat(tmp,L".tmp");
    bool ok=write_pref(tmp,src,n) && MoveFileExW(tmp,path,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);
    if(!ok && window)SetWindowTextW(window,L"Watch 206 / 配置保存失败");
    return ok;
}
static int save(const char *path){
    static uint8_t rgb[WIDTH*HEIGHT*3];
    int i=0;
    lv_refr_now(NULL);
    for(int y=0;y<HEIGHT;y++)for(int x=0;x<WIDTH;x++){
        uint32_t v=pixels[y][x];rgb[i++]=v>>16;rgb[i++]=v>>8;rgb[i++]=v;
    }
    uint8_t *png=NULL;size_t n=0;
    if(lodepng_encode24(&png,&n,rgb,WIDTH,HEIGHT))return 0;
    FILE *f=fopen(path,"wb");if(!f)return 0;
    int ok=fwrite(png,1,n,f)==n;fclose(f);lv_free(png);
    return ok;
}
#include "b09_test.inc"
static int tests(void){
    FILE *out=fopen("test.txt","w");if(!out)return 2;
#define CHECK(expr) do{int ok=(expr);fprintf(out,"%s %s\n",ok?"PASS":"FAIL",#expr);fflush(out);if(!ok){fclose(out);return __LINE__;}}while(0)
    wait_sim(100);
    uint64_t initial=watch_preferences();uint32_t options=system_options();
    CHECK(system_count()==3 && system_unread()==2);
    uint32_t legacy=0xcc064223u;
    CHECK(write_pref(L"legacy.pref",&legacy,4)&&load_pref(L"legacy.pref")&&watch_face()==3);
    CHECK(watch_restore(initial));
    CHECK(write_pref(L"broken.pref",&initial,7)&&!load_pref(L"broken.pref")&&watch_preferences()==initial);
    CHECK(save_pref(L"padded.pref",legacy)&&!load_pref(L"padded.pref"));
    CHECK(!system_restore(0));
    watch_show(INBOX);wait_sim(90);CHECK(save("private.png"));watch_back();wait_sim(90);
    hold_face();press(45,207);press(45,207);press(45,207);CHECK(save("picker-dusk.png"));
    press(288,441);CHECK(watch_face()==3&&!watch_needs_seconds());
    CHECK(save("dusk.png"));
    flushed=0;model.second++;watch_update(&model);wait_sim(80);
    CHECK(flushed==0);model.second--;watch_update(&model);
    swipe(171,117,0,35);CHECK(watch_current()==CONTROL);CHECK(save("control.png"));
    press(99,134);system_demo_notice();CHECK(system_count()==3);
    press(99,134);press(301,135);system_demo_notice();CHECK(system_count()==4);
    press(301,135);press(91,241);CHECK(system_saver());
    swipe(110,331,22,0);CHECK(watch_current()==CONTROL&&system_brightness()>50&&system_brightness()<80);
    press(384,340);CHECK(system_brightness()>=99);press(100,239);
    CHECK(!system_saver());press(295,239);
    press(300,421);CHECK(watch_current()==SETTINGS);CHECK(save("settings.png"));
    press(198,200);press(198,274);CHECK(system_options()!=options);
    press(178,120);CHECK(save_options(L"options.pref",system_options()));
    uint32_t edited=system_options();CHECK(system_restore(options));
    CHECK(load_word(L"options.pref",true)&&system_options()==edited);
    wait_sim(15100);CHECK(watch_asleep());
    watch_sleep(false);CHECK(watch_current()==SETTINGS);
    press(45,43);CHECK(watch_current()==CONTROL);
    swipe(105,231,0,-31);CHECK(watch_current()==HOME);
    swipe(72,165,33,0);CHECK(watch_current()==INBOX);CHECK(save("notifications.png"));
    press(132,119);CHECK(watch_current()==MESSAGE&&system_unread()==2);
    CHECK(save("message.png"));
    watch_sleep(true);watch_sleep(false);wait_sim(90);CHECK(watch_current()==INBOX);
    press(132,119);press(212,423);CHECK(system_count()==3&&watch_current()==INBOX);
    press(188,443);CHECK(watch_current()==CONFIRM);press(91,387);CHECK(system_count()==3);
    press(190,444);press(301,390);CHECK(system_count()==0);CHECK(save("empty.png"));
    for(int i=0;i<12;i++)system_demo_notice();
    wait_sim(90);CHECK(system_count()==8&&system_unread()==8);
    swipe(173,325,0,-31);wait_sim(520);
    CHECK(watch_current()==INBOX&&system_unread()==8);
    swipe(302,177,-33,0);CHECK(watch_current()==HOME);
    CHECK(system_restore(options));
    swipe(301,185,-33,0);CHECK(watch_current()==CARDS&&system_card()==0);
    wait_sim(190);CHECK(save("steps-card.png"));
    swipe(289,223,-33,0);wait_sim(190);CHECK(system_card()==1);CHECK(save("focus-card.png"));
    press(202,232);CHECK(watch_current()==TIMER);press(48,46);CHECK(watch_current()==CARDS);
    swipe(301,185,-33,0);wait_sim(190);CHECK(system_card()==2);CHECK(save("codex-card.png"));
    swipe(301,185,-33,0);CHECK(watch_current()==HOME);
    CHECK(watch_restore(initial));
    watch_show(CONTROL);wait_sim(80);press(90,245);watch_show(HOME);wait_sim(80);
    CHECK(system_saver()&&!watch_needs_seconds());
    flushed=0;model.second++;watch_update(&model);wait_sim(80);CHECK(flushed==0);
    model.second--;watch_update(&model);CHECK(system_restore(options));
    wait_sim(100);CHECK(save("home.png"));
    flushed=0;model.second++;watch_update(&model);wait_sim(80);
    fprintf(out,"Pulse single second update: %u pixels\n",flushed);
    CHECK(flushed>0 && flushed<=108);
    model.second--;watch_update(&model);wait_sim(80);
    press(105,300);CHECK(watch_current()==ACTIVITY);CHECK(save("activity.png"));
    press(54,50);CHECK(watch_current()==HOME);
    press(290,305);CHECK(watch_current()==TIMER);
    press(281,416);CHECK(watch_running());wait_sim(1100);CHECK(watch_seconds()==1499);
    press(54,50);CHECK(watch_current()==HOME);wait_sim(1200);CHECK(watch_seconds()<1499);
    press(290,305);press(280,420);CHECK(!watch_running());
    int before=watch_seconds();wait_sim(1500);CHECK(before==watch_seconds());
    press(113,420);CHECK(watch_seconds()==1500&&!watch_running());
    press(280,420);lv_tick_inc(320000);wait_sim(100);CHECK(save("timer.png"));
    lv_tick_inc(1200000);wait_sim(100);CHECK(!watch_running()&&watch_seconds()==0);
    press(54,50);press(209,412);CHECK(watch_current()==CODEX);CHECK(save("codex.png"));
    CHECK(demo_key('Q') && demo_key('C') && bridge_quota()==-1 && bridge_state()==BR_DONE);watch_update(&model);wait_sim(100);
    CHECK(save("done.png"));press(54,50);CHECK(watch_current()==HOME);
    CHECK(demo_key('Q') && demo_key('C') && bridge_quota()==72 && bridge_state()==BR_RUNNING);watch_update(&model);
    watch_show(TIMER);press(110,422);watch_back();
    uint64_t original=watch_preferences();
    CHECK(!watch_restore(0)&&!watch_restore(0xa0000000u));
    hold_face();CHECK(watch_current()==PICKER);
    swipe(308,208,-33,0);CHECK(watch_current()==PICKER);
    CHECK(save("picker.png"));
    press(290,444);CHECK(watch_current()==HOME&&watch_face()==1);
    CHECK(save("orbit.png"));
    static uint32_t baseline[HEIGHT][WIDTH];
    memcpy(baseline,pixels,sizeof pixels);
    unsigned peak=0;
    for(int i=1;i<=60;i++){
        flushed=0;
        model.second=(37+i)%60;watch_update(&model);wait_sim(60);
        if(flushed>peak)peak=flushed;
    }
    fprintf(out,"Analog peak partial update: %u pixels per second\n",peak);
    CHECK(peak>0 && peak<WIDTH*HEIGHT/2);
    CHECK(!memcmp(baseline,pixels,sizeof pixels));
    press(309,420);CHECK(watch_current()==TIMER);watch_back();
    hold_face();press(360,209);press(290,444);
    CHECK(watch_face()==2&&!watch_needs_seconds());
    CHECK(save("quiet.png"));
    press(320,145);CHECK(watch_current()==ENERGY);
    watch_back();wait_sim(80);
    flushed=0;
    unsigned u=watch_updates();
    for(int i=0;i<60;i++){model.second=i;watch_update(&model);wait_sim(60);}
    CHECK(watch_updates()==u && flushed==0);
    watch_data backup=model;
    model.hour=23;model.minute=58;model.weekday=0;model.steps=12345;model.battery=100;
    watch_update(&model);wait_sim(100);CHECK(save("quiet-wide.png"));
    model=backup;watch_update(&model);
    model.second=37;watch_update(&model);
    swipe(150,331,0,-32);CHECK(watch_current()==LAUNCHER);
    CHECK(save("apps.png"));press(192,414);CHECK(watch_current()==PICKER);
    press(45,205);press(45,205);press(118,440);CHECK(watch_current()==EDITOR);
    CHECK(save("editor.png"));
    press(181,146);press(105,442);CHECK(watch_current()==PICKER);
    watch_back();CHECK(watch_face()==2&&watch_slot(0)==3);
    hold_face();press(45,205);press(45,205);press(118,440);
    press(181,146);press(187,298);press(288,441);
    CHECK(watch_face()==0&&watch_slot(0)==1&&watch_slot(1)==0&&watch_slot(2)==3);
    CHECK(save("custom.png"));CHECK(save_pref(L"test.pref",watch_preferences()));
    CHECK(watch_restore(original)&&watch_slot(2)==2);
    CHECK(load_pref(L"test.pref")&&watch_slot(2)==3);
    hold_face();press(360,209);press(290,444);
    CHECK(watch_face()==1 && watch_slot(0)==0&&watch_slot(1)==1);
    hold_face();press(45,208);press(290,444);
    CHECK(watch_face()==0&&watch_slot(0)==1&&watch_slot(2)==3);
    press(107,299);CHECK(watch_current()==TIMER);
    press(280,422);CHECK(watch_running());
    watch_show(ACTIVITY);unsigned t=watch_timer_events();u=watch_updates();
    wait_sim(5000);CHECK(watch_timer_events()==t && watch_updates()==u);
    watch_sleep(true);CHECK(watch_asleep()&&!watch_needs_seconds());
    model.steps++;watch_update(&model);wait_sim(1000);
    CHECK(watch_updates()==u && watch_timer_events()==t);
    lv_tick_inc(1500000);wait_sim(100);
    CHECK(!watch_running() && watch_timer_events()==t+1 && watch_seconds()==0);
    watch_sleep(false);CHECK(watch_current()==ACTIVITY&&watch_updates()==u+1);
    watch_back();CHECK(watch_restore(original));wait_sim(160);
    lv_mem_monitor_t before_mem,after_mem;
    lv_mem_monitor(&before_mem);
    for(int i=0;i<40;i++){
        for(int j=1;j<PAGE_COUNT;j++){watch_show((watch_page)j);wait_sim(40);}
        watch_show(HOME);wait_sim(40);
    }
    wait_sim(160);lv_mem_monitor(&after_mem);
    fprintf(out,"LVGL free before/after %d page changes: %zu / %zu bytes\n",40*PAGE_COUNT,before_mem.free_size,after_mem.free_size);
    CHECK(after_mem.free_size+1024>=before_mem.free_size);
    CHECK(lv_mem_test()==LV_RESULT_OK);
    // Same simulated input and tick cadence across UI releases. Host elapsed time
    // includes LVGL layout, rendering and RGB565 conversion, excludes Win32 paint.
    {
        LARGE_INTEGER freq,start,end;
        QueryPerformanceFrequency(&freq);
        uint32_t saved=system_options();
        CHECK(system_restore((saved|0x8000u)&~0x2000u));
        watch_show(HOME);wait_sim(250);
        frames=flushed=0;
        QueryPerformanceCounter(&start);
        for(int pass=0;pass<12;pass++){
            swipe(289,223,-33,0);wait_sim(200);
            CHECK(watch_current()==CARDS);
            swipe(81,223,33,0);wait_sim(200);
            CHECK(watch_current()==HOME);
        }
        QueryPerformanceCounter(&end);
        fprintf(out,"12 card round trips: %.3f host ms, %u frames, %u pixels\n",
            1000.0*(end.QuadPart-start.QuadPart)/freq.QuadPart,frames,flushed);
        CHECK(system_restore(saved));
    }
#include "design_test.inc"
#include "debug_test.inc"
    CHECK(lv_mem_test()==LV_RESULT_OK);
#include "b02a_test.inc"
#include "b02b_test.inc"
    CHECK(lv_mem_test()==LV_RESULT_OK);
#include "b03a_test.inc"
#include "b04a_test.inc"
    CHECK(lv_mem_test()==LV_RESULT_OK);
#include "b05a_test.inc"
    CHECK(lv_mem_test()==LV_RESULT_OK);
#include "b05b_test.inc"
    CHECK(lv_mem_test()==LV_RESULT_OK);
#include "b05c_test.inc"
    CHECK(lv_mem_test()==LV_RESULT_OK);
#include "daily_test.inc"
    CHECK(lv_mem_test()==LV_RESULT_OK);
#include "shift_test.inc"
    CHECK(lv_mem_test()==LV_RESULT_OK);
#include "b06a_test.inc"
    CHECK(lv_mem_test()==LV_RESULT_OK);
#include "b07a_test.inc"
    CHECK(lv_mem_test()==LV_RESULT_OK);
#include "b08m_test.inc"
    CHECK(lv_mem_test()==LV_RESULT_OK);
    fclose(out);return 0;
}
#ifdef WATCH206_MUSIC
#include "music_test.inc"
#include "sheet_test.inc"
#endif
int WINAPI WinMain(HINSTANCE instance,HINSTANCE prev,LPSTR args,int show){
    (void)prev;
    if(strstr(args,"--test")){
        testing=true;
        if(!strcmp(args,"--test-restart-start"))fake_wall=1735689598000ULL;
        if(!strcmp(args,"--test-restart-check"))fake_wall=1735689603000ULL;
        svc_bind((svc_platform){NULL,utc_ms,read_slot,write_slot,record_event});
#ifdef WATCH206_MUSIC
        if(!strcmp(args,"--test-music-move") && !write_slot(7,legacy_grid,sizeof legacy_grid))return 9;
#endif
        setup();
#ifdef WATCH206_MUSIC
        if(!strcmp(args,"--test-music-move"))return music_order_test(true);
        if(!strcmp(args,"--test-music-restore"))return music_order_test(false);
        if(!strcmp(args,"--test-music"))return music_tests();
        if(!strcmp(args,"--test-music-empty"))return music_bounds(true);
        if(!strcmp(args,"--test-music-sheets"))return sheets_test(false);
        if(!strcmp(args,"--test-music-reopen"))return sheets_test(true);
        if(!strcmp(args,"--test-music-seek"))return music_seek_test();
        if(!strcmp(args,"--test-music-cap"))return music_bounds(false);
#endif
        // Two isolated process invocations sharing only a synthetic test slot.
        if(!strcmp(args,"--test-restart-start")){
            watch_show(POMODORO);wait_sim(240);press(280,420);
            if(!focus_running())return 9;
            watch_show(ALARMS);wait_sim(240);
            press(110,350);press(120,116);press(120,116);press(278,416);
            watch_show(STOPWATCH);wait_sim(240);
            press(280,420);wait_sim(750);press(110,420);
            if(!chrono_running() || chrono_laps()!=1)return 5;
            watch_show(TIMER);wait_sim(150);
            watch_timer_set(1500);
            press(280,422);
            return watch_running() && watch_timer_checkpoint()?0:3;
        }
        if(!strcmp(args,"--test-restart-check")){
            if(!focus_running() || focus_remaining()!=1495000u)return 10;
            if(!chrono_running() || chrono_laps()!=1 || chrono_elapsed()<5750)return 6;
            if(system_count()!=4)return 7;
            alarms_resync();
            if(system_count()!=4)return 8;
            return watch_timer_restore() && watch_running() && watch_seconds()==1495?0:4;
        }
        if(!strcmp(args,"--test-mono-restart")){
            if(!svc_load_preferences(STORE_OPTIONS) || ((system_options()>>7)&3)!=1)return 20;
            watch_show(LAUNCHER);wait_sim(320);press(74,120);
            if(watch_current()!=CODEX)return 21;
            watch_show(CARDS);wait_sim(320);press(200,104);
            return watch_current()==TIMER?0:22;
        }
        if(!strcmp(args,"--test-mono"))return mono_tests();
        return tests();
    }
    SetProcessDPIAware();
#ifdef WATCH206_MUSIC
    // Portable preview uses its own local directory, never the system simulator profile.
    DWORD len=0;
    if(CreateDirectoryW(L"TF4-preferences",NULL) || GetLastError()==ERROR_ALREADY_EXISTS){
        wcscpy(directory,L"TF4-preferences");len=(DWORD)wcslen(directory);
    }
#else
    DWORD len=GetEnvironmentVariableW(L"LOCALAPPDATA",directory,MAX_PATH);
#endif
    if(!len || len>=MAX_PATH-40)directory[0]=0;
    svc_bind((svc_platform){uptime_ms,utc_ms,read_slot,write_slot,record_event});
    svc_bind_local(civil_ms);
    sample_clock();setup();
#ifdef WATCH206_MUSIC
    lv_timer_create(music_clock,20,NULL);
#endif
    watch_select_face(4); // Mono on first launch, saved preferences still win.
    svc_load_preferences(STORE_OPTIONS);
    svc_load_preferences(STORE_FACE);
#if defined(WATCH206_MUSIC) && defined(WATCH206_WIRELESS)
    wireless_ui_init();
#endif
    uint64_t stored=watch_preferences();uint32_t saved_options=system_options();
    WNDCLASSW wc={0};
    wc.hInstance=instance;wc.lpszClassName=L"Watch206";wc.lpfnWndProc=proc;
    wc.hCursor=LoadCursor(NULL,IDC_ARROW);
    if(!RegisterClassW(&wc))return 1;
    DWORD flags=WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX;
    RECT r={0,0,WIDTH,HEIGHT};AdjustWindowRect(&r,flags,FALSE);
    window=CreateWindowW(wc.lpszClassName,L"Watch 206    /    LVGL  9.5    /    离线演示",
        flags,CW_USEDEFAULT,CW_USEDEFAULT,r.right-r.left,r.bottom-r.top,NULL,NULL,instance,NULL);
    if(!window)return 2;
    lv_timer_pause(lv_indev_get_read_timer(lv_indev_get_next(NULL)));
    watch_timer_restore();
    ShowWindow(window,show);
    DWORD last=GetTickCount(),clock_at=last;
    unsigned clock_delay=0;
    MSG msg;
    for(;;){
        DWORD now=GetTickCount();lv_tick_inc(now-last);last=now;
        while(PeekMessageW(&msg,NULL,0,0,PM_REMOVE)){
            if(msg.message==WM_QUIT){chrono_checkpoint();focus_checkpoint();watch_timer_checkpoint();return 0;}
            TranslateMessage(&msg);DispatchMessageW(&msg);
        }
        now=GetTickCount();
        lv_tick_inc(now-last);last=now;
        bool clock_visible=!watch_asleep() || power_state()==P_AOD;
        if(clock_visible && (clock_dirty || now-clock_at>=clock_delay ||
           (watch_needs_seconds() && clock_delay>1000))){
            clock_dirty=false;
            SYSTEMTIME wall;GetLocalTime(&wall);
            sample_clock();watch_update(&model);clock_at=now;
            clock_delay=(watch_needs_seconds()?1:60-wall.wSecond)*1000-wall.wMilliseconds;
        }
        uint32_t delay=lv_timer_handler();
        if(!down && saved_options!=system_options()){
            saved_options=system_options();
            svc_save_preferences(STORE_OPTIONS);
        }
        if(stored!=watch_preferences()){
            stored=watch_preferences();
            svc_save_preferences(STORE_FACE);
        }
        display_power();
        if(!watch_asleep() || power_state()==P_AOD){
            DWORD elapsed=now-clock_at;
            DWORD next=!clock_visible || elapsed>=clock_delay || (watch_needs_seconds() && clock_delay>1000)
                       ?0:clock_delay-elapsed;
            if(delay>next)delay=next;
        }
        MsgWaitForMultipleObjects(0,NULL,FALSE,delay,QS_ALLINPUT);
    }
}

