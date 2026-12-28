#include <stdint.h>
#include <math.h>
typedef struct { int hz, threshold, filter, gap, motion; } tuning;
#define BASELINE {25,140,45,320,300}
static int valid(tuning p){
    return (p.hz==10 || p.hz==25 || p.hz==50) &&
        p.threshold>=40 && p.threshold<=800 && p.filter>=5 && p.filter<=100 &&
        p.gap>=180 && p.gap<=1200 && p.motion>=100 && p.motion<=600;
}
typedef struct { int smooth, armed, count; uint32_t last; } detector;
// QMI CTRL2=0x16, +/-4 g. Integer mg, rising edge with half-height rearm.
static int detect_step(detector *d,tuning p,uint32_t t,int x,int y,int z){
    int mg=(int)(sqrt((double)x*x+(double)y*y+(double)z*z)*1000/8192)-1000;
    d->smooth+=(mg-d->smooth)*p.filter/100;
    if(d->smooth<p.threshold/2)d->armed=1;
    if(!d->armed || d->smooth<p.threshold)return 0;
    d->armed=0;
    if(d->count && t-d->last<(unsigned)p.gap)return 0;
    d->last=t;
    d->count++;
    return 1;
}
#ifdef _WIN32
__declspec(dllexport) int evaluate(detector *d,tuning *p,uint32_t t,int x,int y,int z){
    return valid(*p)?detect_step(d,*p,t,x,y,z):-1;
}
#endif
