// Real LVGL headless benchmark: unchanged styles after a settled card animation.
#include <assert.h>
#include <stdio.h>
#include <time.h>
#include "shell.c"
void ios_dismiss(uint32_t token){(void)token;}
static uint16_t pixels[W*40],screen[H][W];
static unsigned long long drawn, frames;
static void flush(lv_display_t *d,const lv_area_t *a,uint8_t *buf){
    for(int y=a->y1;y<=a->y2;y++){int n=a->x2-a->x1+1;memcpy(&screen[y][a->x1],buf,2*n);buf+=2*n;drawn+=n;}
    if(lv_display_flush_is_last(d))frames++;
    lv_display_flush_ready(d);
}
static void pump(unsigned count){while(count--){lv_tick_inc(16);lv_timer_handler();}}
static uint64_t checksum(void){uint64_t h=1469598103934665603ULL;for(unsigned y=0;y<H;y++)for(unsigned x=0;x<W;x++)h=(h^screen[y][x])*1099511628211ULL;return h;}
int main(void){
    lv_init();lv_display_t *d=lv_display_create(W,H);
    lv_display_set_color_format(d,LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(d,pixels,NULL,sizeof pixels,LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(d,flush);
    watch_data model={.month=12,.day=28,.hour=10,.minute=28,.battery=80,.quota=-1};
    watch_init(&model);deck.mask=127;watch_show(CARDS);
    pump(40);assert(!view.grid && view.n>0);
    int pos=view.limit/2;
    place(NULL,pos);pump(6);
    uint64_t initial=checksum();drawn=frames=0;clock_t start=clock();
    for(int i=0;i<100;i++){place(NULL,pos);pump(1);}
    uint64_t end=checksum();assert(initial==end);
    printf("unchanged_card reposition_count=100 items=%d redraw_pixels=%llu frames=%llu cpu_ms=%.3f hash=%016llx\n",view.n,drawn,frames,1000.0*(clock()-start)/CLOCKS_PER_SEC,(unsigned long long)end);
    drawn=frames=0;start=clock();for(int i=0;i<100;i++){place(NULL,view.limit?i%(view.limit+1):0);pump(1);}
    printf("moving_card redraw_pixels=%llu frames=%llu cpu_ms=%.3f hash=%016llx\n",drawn,frames,1000.0*(clock()-start)/CLOCKS_PER_SEC,(unsigned long long)checksum());
    return 0;
}
