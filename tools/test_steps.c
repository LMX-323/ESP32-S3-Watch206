/* Pure C host regression; same detector and daily integration as firmware.
 * cc -O2 -Wall -Wextra -Werror -Iidf/main/motion tools/test_steps.c \
 *   idf/main/motion/{daily,aos_step_detect}.c -lm -o /tmp/test_steps
 * /tmp/test_steps
 */
#include "daily.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>

static unsigned synthetic_walk(unsigned n, unsigned period, float amp,
                               unsigned sample, bool jitter, bool alternate)
{
    aos_step_detect_t d;
    aos_step_detect_init(&d);
    unsigned total=0;
    for (unsigned t=0; t<=5000+n*period+2000;) {
        float mag=1.f;
        if (t>=5000 && t<5000+n*period) {
            float phase=6.283185307f*(t-5000)/period;
            mag+=amp*sinf(phase)*(1.f+(alternate?0.12f*sinf(phase/2):0.f));
        }
        /* Also exercises uint32_t timestamp wrap in interpolation. */
        int delta=aos_step_detect_feed(&d, UINT32_MAX-255u+t, mag);
        assert(delta>=0 && delta<=AOS_STEP_PENDING_MAX);
        total+=(unsigned)delta;
        int variation=jitter?((int)((t/sample)%5)-2)*2:0;
        t+=(unsigned)((int)sample+variation);
    }
    return total;
}

static void stationary_and_gap(void)
{
    aos_step_detect_t d;
    aos_step_detect_init(&d);
    for(unsigned i=0;i<200;i++) {
        float a=(i==60 || i==85 || i==160)?1.9f:1.f;
        assert(aos_step_detect_feed(&d,i*40,a)==0);
    }
    /* A stale, regular burst must not survive a sensor gap or duplicate
     * timestamp. Incomplete peaks cannot be credited across it. */
    for(unsigned i=200;i<230;i++) {
        float a=1.f+0.16f*sinf(6.283185307f*(i-200)*40/600);
        assert(aos_step_detect_feed(&d,i*40,a)==0);
    }
    assert(aos_step_detect_feed(&d,20000,1.f)==0);
    assert(aos_step_detect_feed(&d,20000,1.8f)==0);
    assert(d.pending==0 && !d.walking && d.hist_count==1);
    for(unsigned i=1;i<=100;i++) assert(aos_step_detect_feed(&d,20000+i*40,1.f)==0);
}

static void integration(void)
{
    motion_state m;
    motion_reset(&m);
    unsigned added,total=0;
    for(unsigned i=0;i<24;i++){
        wrist_event e=motion_feed(&m,i*40,-4000,-5600,-4700,&added);
        total+=added;
        assert(e==WRIST_NONE);
    }
    unsigned up=0;
    for(unsigned i=24;i<48;i++){
        wrist_event e=motion_feed(&m,i*40,7400,0,-3500,&added);
        total+=added;
        if(e==WRIST_UP)++up;
    }
    assert(up==1 && total==0);
    day_record day={.version=DAY_VERSION,.day=1,.steps=12};
    assert(!day_update(&day,1,5) && day.steps==17);
    assert(!day_update(&day,0,2) && day.steps==19);
    assert(day_update(&day,2,3) && day.steps==3);
}

int main(void)
{
    unsigned cases=0;
    stationary_and_gap();
    integration();
    for (unsigned period=400;period<=1000;period+=200) {
        for (unsigned n=6;n<=20;n++) {
            assert(synthetic_walk(n,period,.16f,40,false,false)==n);
            assert(synthetic_walk(n,period,.11f,40,true,true)==n);
            assert(synthetic_walk(n,period,.16f,100,true,true)==n);
            cases+=3;
        }
        assert(synthetic_walk(4,period,.16f,40,false,false)==0);
        assert(synthetic_walk(4,period,.11f,40,true,true)==0);
        assert(synthetic_walk(4,period,.16f,100,true,true)==0);
        cases+=3;
    }
    printf("PASS %u synthetic bouts, impulses, gap/reset, wrap, wrist, daily rollover; detector=%zu bytes\n",
           cases,sizeof(aos_step_detect_t));
    return 0;
}
