#include "face_canvas.h"

// A single launch badge can span several LVGL refresh strips. Compute its
// samples in symbol coordinates once, so changing the strip boundaries
// never moves a subpixel. Only the short hand-off needs this 3.5 KiB mask.
enum { LIFT_SIZE=60 };
static struct {
    uint8_t *pixels;
    lv_image_dsc_t image;
    int scale;
} lift;
void release_launch_glyph(void){
    if(lift.pixels)artwork_release(&lift.image,lift.pixels);
    lift.pixels=NULL;
    lift.scale=0;
}
static bool lift_mask(const lv_image_dsc_t *src,int dx,int dy,int scale){
    // Only one symbol is in flight until page_end. If the allocation fails,
    // use the original mask for the entire transition.
    if(lift.scale<0)return false;
    if(lift.scale==scale)return true;
    if(!lift.pixels){
        lift.pixels=artwork_alloc(LIFT_SIZE*LIFT_SIZE);
        if(!lift.pixels){lift.scale=-1;return false;}
        lift.image=(lv_image_dsc_t){
            .header={.magic=LV_IMAGE_HEADER_MAGIC,.cf=LV_COLOR_FORMAT_A8,
                     .w=LIFT_SIZE,.h=LIFT_SIZE,.stride=LIFT_SIZE},
            .data_size=LIFT_SIZE*LIFT_SIZE,.data=lift.pixels};
    }
    // Q16 inverse step, Q8 weights, transparent outside the cropped ink.
    int step=((1<<24)+scale/2)/scale;
    int w=src->header.w,h=src->header.h,pitch=src->header.stride;
    int x0=-dx*65536-step*(LIFT_SIZE/2),v=-dy*65536-step*(LIFT_SIZE/2);
    uint8_t *dst=lift.pixels;
    for(int y=0;y<LIFT_SIZE;y++,v+=step){
        int j=(v>>16),fy=(v>>8)&255;
        const uint8_t *top=(unsigned)j<h?src->data+j*pitch:NULL;
        const uint8_t *bottom=(unsigned)(j+1)<h?src->data+(j+1)*pitch:NULL;
        if(!top && !bottom){memset(dst,0,LIFT_SIZE);dst+=LIFT_SIZE;continue;}
        for(int x=0,u=x0;x<LIFT_SIZE;x++,u+=step){
            int i=(u>>16),fx=(u>>8)&255;
            int a=0,b=0;
            if((unsigned)i<w)a=(top?top[i]*(256-fy):0)+(bottom?bottom[i]*fy:0);
            if((unsigned)(i+1)<w)b=(top?top[i+1]*(256-fy):0)+(bottom?bottom[i+1]*fy:0);
            *dst++=(uint8_t)((a*(256-fx)+b*fx+32768)>>16);
        }
    }
    lift.scale=scale;
    return true;
}
