// Watch206 CPU calibration. RGB565 renders end in RAM, with no panel transfers.
#include "internal.h"
#include "src/core/lv_global.h"
#include "src/misc/lv_area_private.h"

#ifdef ESP_PLATFORM
#include "esp_attr.h"
#include "esp_cpu.h"
#include "esp_err.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "esp_psram.h"
#include "esp_private/esp_clk.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#if !CONFIG_APP_BUILD_TYPE_RAM || CONFIG_APP_BUILD_BOOTLOADER || CONFIG_APP_BUILD_USE_FLASH_SECTIONS
#error This program must be linked as a RAM application
#endif
#if CONFIG_PM_ENABLE || CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ != 240 || CONFIG_SPIRAM_SPEED != 80 || !CONFIG_SPIRAM_MODE_OCT
#error Check CPU and PSRAM settings
#endif
// Override IDF's weak default. A RAM-only benchmark never needs to unlock flash.
esp_err_t IRAM_ATTR bootloader_flash_unlock(void) { return ESP_OK; }
static uint32_t micros(void) { return (uint32_t)esp_timer_get_time(); }
static uint32_t cycle_counter(void) { return esp_cpu_get_cycle_count(); }
static void pause_ms(unsigned ms) { vTaskDelay(pdMS_TO_TICKS(ms)); }
static void *buffer(size_t n) { return heap_caps_malloc(n, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA); }
static void *external(size_t n) { return heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); }
#else
#include <stdlib.h>
#include <time.h>
static uint32_t micros(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000000u + t.tv_nsec / 1000;
}
static void pause_ms(unsigned ms) { (void)ms; }
#define buffer malloc
#define external malloc
static uint32_t cycle_counter(void) { return 240u*micros(); }
#endif

enum { ROWS=38, BYTES=W*ROWS*2, TRIALS=9, SCENES=10 };
static const char *names[]={"mono","control","apps","slide","partial",
                            "battery","tile","cover","fade","plain"};
static struct {
    uint64_t cycles;
    struct { unsigned tasks, large_px; } frame;
} perf;
#include "assets.h"  // Actual Watch206 glyphs and sim/timing.inc's count_draw.
typedef struct { unsigned pixels, chunks, tasks, model_us, samples[TRIALS], ticks[TRIALS]; } result;
static result results[SCENES];
static unsigned started, elapsed, pixels, chunks, model_us;
static bool counting;

static void align_dirty(lv_event_t *e) {
    lv_area_t *a=lv_event_get_param(e);
    a->x1&=~1; a->y1&=~1; a->x2|=1; a->y2|=1;
}
static void start(lv_event_t *e) {
    (void)e;
    pixels=chunks=elapsed=model_us=0;
    perf.cycles=24000;
    perf.frame.tasks=perf.frame.large_px=0;
    started=micros();
}
static void flush(lv_display_t *d,const lv_area_t *a,uint8_t *buf) {
    unsigned n=lv_area_get_size(a);
    lv_draw_sw_rgb565_swap(buf,n);
    if(lv_display_flush_is_last(d)) elapsed=micros()-started;
    pixels+=n;
    chunks++;
    if(counting) {
        // Same per-strip rounding as --cpu=1000, excluding QSPI and DMA wait.
        model_us+=(unsigned)((perf.cycles+3ull*n+4800+239)/240);
        perf.cycles=0;
    }
    lv_display_flush_ready(d);
}

// Use the production box, label and vector glyph routines. Static fixtures
// avoid the cost of input, animation pacing, user content and wall-clock time.
static void status(lv_obj_t *page) {
    glyph(page,228,10,WIFI,GRAY);
    glyph(page,262,10,RADIO,WHITE);
    lv_obj_t *cell=box(page,301,16,40,22,6,WHITE);
    label(cell,0,3,40,&metric_17,0,"86");
    box(page,343,22,3,10,2,GRAY);
}
static lv_obj_t *face(lv_obj_t *page) {
    status(page);
    label(page,0,153,W,UI_BODY,GRAY,"12月24日   周四");
    lv_obj_t *digits=label(page,0,203,W,&dial_126,WHITE,"10:28");
    lv_obj_set_style_text_letter_space(digits,4,0);
    glyph(page,41,422,ACTIVITY,GRAY);
    label(page,80,426,100,&metric_28,WHITE,"6,832");
    glyph(page,257,421,TEMP,GRAY);
    label(page,292,426,86,&metric_28,WHITE,"--°C");
    return digits;
}
static void controls(lv_obj_t *page) {
    status(page);
    label(page,64,16,68,&metric_17,WHITE,"10:28");
    for(int i=0;i<2;i++) {
        lv_obj_t *track=box(page,20,56+i*70,370,60,30,PANEL);
        box(track,0,0,i?168:260,60,30,UI_LIGHT);
        glyph(track,13,13,i?RADIO:SUN,DARK);
    }
    const int icons[]={WIFI,RADIO,DND,SAVE_POWER};
    const char *titles[]={"Wi-Fi","蓝牙","勿扰","省电"};
    for(int i=0;i<4;i++) {
        lv_obj_t *tile=box(page,20+i%2*190,196+i/2*145,180,135,24,i<2?SKY:PANEL);
        glyph(tile,72,22,icons[i],i<2?DARK:WHITE);
        label(tile,0,68,180,UI_BODY,i<2?DARK:WHITE,titles[i]);
    }
}
static void grid(lv_obj_t *page) {
    status(page);
    const int icons[]={ACTIVITY,TIMER,CODEX,ALARMS,INBOX,STOPWATCH,POMODORO,MONTH_VIEW,PICKER};
    const char *titles[]={"今日活动","计时器","消息","闹钟","消息","秒表","番茄钟","月历","表盘管理"};
    for(int i=0;i<9;i++) {
        lv_obj_t *item=box(page,20+i%3*127,54+i/3*139,116,128,0,0);
        box(item,21,6,74,74,18,PANEL);
        glyph(item,41,26,icons[i],(i%2)?TEAL:CORAL);
        label(item,0,89,116,UI_BODY,WHITE,titles[i]);
    }
}
static bool measure(lv_display_t *display, unsigned id) {
    lv_obj_t *screen=lv_screen_active();
    lv_obj_clean(screen);
    lv_obj_t *page=box(screen,0,0,W,H,0,0);
    lv_obj_t *dirty=screen;
    switch(id) {
    case 0: face(page); break;
    case 1: controls(page); break;
    case 2: grid(page); break;
    case 3: // Fixed mid-transition sample, with blending and clipping.
        face(page);
        lv_obj_t *sheet=box(screen,0,-210,W,H,0,0);
        controls(sheet);
        lv_obj_set_style_opa(sheet,208,0);
        break;
    case 4: dirty=face(page); break;
    case 5:
        face(page);
        dirty=lv_obj_get_child(page,2); // battery indicator
        break;
    case 6:
        controls(page);
        dirty=lv_obj_get_child(page,-1); // one control tile
        break;
    case 7:
        face(page);
        grid(box(screen,0,165,W,H,0,0));
        break;
    case 8:
        face(page);
        lv_obj_t *overlay=box(screen,0,-355,W,H,0,0);
        controls(overlay);
        lv_obj_set_style_opa(overlay,128,0);
        break;
    case 9: break; // bare RGB565 fill
    }
    lv_refr_now(display);
    lv_draw_unit_t *sw=LV_GLOBAL_DEFAULT()->draw_info.unit_head;
    if(!sw || !sw->evaluate_cb) return false;
    result *r=&results[id];
    // Score a separate pass. The timing samples run the original renderer.
    sw_evaluate=sw->evaluate_cb;
    sw->evaluate_cb=count_draw;
    counting=true;
    lv_obj_invalidate(dirty);
    lv_refr_now(display);
    counting=false;
    sw->evaluate_cb=sw_evaluate;
    r->pixels=pixels; r->chunks=chunks; r->model_us=model_us; r->tasks=perf.frame.tasks;
#ifndef ESP_PLATFORM
    printf("W206 LARGE %s %u\n",names[id],perf.frame.large_px);
#endif
    if(!pixels || !chunks || !model_us || !r->tasks) return false;
    if(dirty!=screen ? pixels>=W*H : pixels!=W*H) return false;
    for(int t=-1;t<TRIALS;t++) {
        pause_ms(8+4*((t+1)%3));
        lv_obj_invalidate(dirty);
        uint32_t begin=cycle_counter();
        lv_refr_now(display);
        uint32_t ticks=cycle_counter()-begin;
        if(!elapsed || pixels!=r->pixels || chunks!=r->chunks) return false;
        if(t>=0) { r->samples[t]=elapsed; r->ticks[t]=ticks; }
    }
    return true;
}
static bool run(void) {
#ifdef ESP_PLATFORM
    if(esp_clk_cpu_freq()!=240000000 || xPortGetCoreID()!=1 ||
       !esp_psram_is_initialized() || esp_psram_get_size()!=8u*1024*1024) return false;
#endif
    void *a=buffer(BYTES), *b=buffer(BYTES);
    // Exercise cached external reads even though executable code is in IRAM.
    void *text=external(sizeof(watch_22_bits)), *clock=external(sizeof(dial_126_bits));
    if(!a || !b || !text || !clock) return false;
    watch_22_fmt.glyph_bitmap=memcpy(text,watch_22_bits,sizeof(watch_22_bits));
    dial_126_fmt.glyph_bitmap=memcpy(clock,dial_126_bits,sizeof(dial_126_bits));
    lv_init();
    lv_display_t *d=lv_display_create(W,H);
    if(!d) return false;
    lv_display_set_color_format(d,LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(d,a,b,BYTES,LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(d,flush);
    lv_display_add_event_cb(d,align_dirty,LV_EVENT_INVALIDATE_AREA,NULL);
    lv_display_add_event_cb(d,start,LV_EVENT_REFR_START,NULL);
    for(unsigned id=0;id<SCENES;id++) if(!measure(d,id)) return false;
    return true;
}
static void report(void) {
#ifdef ESP_PLATFORM
    puts("W206 BEGIN S3 240 8388608 80 410 502 38 9 CCOUNT");
#else
    puts("W206 BEGIN HOST 0 0 0 410 502 38 9");
#endif
    for(int id=0;id<SCENES;id++) {
        result *r=&results[id];
        printf("W206 ROW %s %u %u %u %u",names[id],r->pixels,r->chunks,r->tasks,r->model_us);
        for(int i=0;i<TRIALS;i++) printf(" %u",r->samples[i]);
        putchar('\n');
        printf("W206 CYC %s",names[id]);
        for(int i=0;i<TRIALS;i++) printf(" %u",r->ticks[i]);
        putchar('\n');
        pause_ms(40);
    }
    puts("W206 END");
    fflush(stdout);
}
#ifdef ESP_PLATFORM
void app_main(void) {
    pause_ms(1200);
    bool ok=run();
    for(int i=0;i<3;i++) {
        if(ok) report();
        else puts("W206 ERROR check CPU, PSRAM, DMA memory or render passes");
        pause_ms(850);
    }
    // A host can also reset the device via the USB serial/JTAG interface.
    esp_restart();
}
#else
int main(void) {
    if(!run()) return 1;
    report();
    return 0;
}
#endif
