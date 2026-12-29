#include "internal.h"
#include "face_canvas.h"
#include <stdlib.h>
#include "src/misc/cache/instance/lv_image_cache.h"
#include "src/draw/lv_image_decoder_private.h"
#include "dusk_rows.inc"
#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#endif

void *artwork_alloc(size_t bytes){
#ifdef ESP_PLATFORM
    // Keep the display DMA pool and a reserve for media decoding untouched.
    const uint32_t caps=MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT;
    if(heap_caps_get_free_size(caps)<bytes+512u*1024u)return NULL;
    return heap_caps_malloc(bytes,caps);
#else
    // Exercise every optional-cache fallback with the unmodified simulator.
    if(getenv("WATCH206_SIM_NO_ART_CACHE"))return NULL;
    return malloc(bytes);
#endif
}
void artwork_release(const void *src,void *data){
    lv_image_cache_drop(src);
    free(data);
}
#if LV_USE_CANVAS
// app_main restores preferences while the display is locked, on a smaller
// stack than the LVGL task. Rasterize only surviving artwork on that task,
// just before the first layout/paint. Deletion cancels unrendered work.
static void prepare_scene(lv_event_t *e){
    lv_obj_t *canvas=lv_event_get_user_data(e);
    lv_display_t *display=lv_obj_get_display(canvas);
    lv_display_remove_event_cb_with_user_data(display,prepare_scene,canvas);
    // face_canvas_refresh already scheduled the affected area. A second,
    // late invalidation from finish_layer would bypass the opening aperture.
    lv_display_enable_invalidation(display,false);
    lv_obj_send_event(canvas,LV_EVENT_REFRESH,NULL);
    lv_display_enable_invalidation(display,true);
}
void face_canvas_refresh(lv_obj_t *canvas){
    lv_display_t *display=lv_obj_get_display(canvas);
    lv_display_remove_event_cb_with_user_data(display,prepare_scene,canvas);
    lv_display_add_event_cb(display,prepare_scene,LV_EVENT_REFR_START,canvas);
    lv_obj_invalidate(canvas);
}
static void release_scene(lv_event_t *e){
    lv_obj_t *canvas=lv_event_get_target_obj(e);
    lv_display_remove_event_cb_with_user_data(lv_obj_get_display(canvas),prepare_scene,canvas);
    artwork_release(lv_canvas_get_draw_buf(canvas),lv_event_get_user_data(e));
}
lv_obj_t *face_canvas(lv_obj_t *p,int x,int y,int width,int height,lv_event_cb_t render){
    if(width<=0 || width>W || height<=0 || height>380)return NULL;
    int stride=lv_draw_buf_width_to_stride(width,LV_COLOR_FORMAT_RGB565);
    size_t bytes=(size_t)stride*height;
    uint16_t *pixels=artwork_alloc(bytes);
    if(!pixels)return NULL;
    lv_obj_t *o=lv_canvas_create(p);
    lv_obj_remove_style_all(o);
    lv_obj_remove_flag(o,LV_OBJ_FLAG_CLICKABLE|LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(o,x,y);lv_obj_set_size(o,width,height);
    lv_obj_add_event_cb(o,release_scene,LV_EVENT_DELETE,pixels);
    lv_canvas_set_buffer(o,pixels,width,height,LV_COLOR_FORMAT_RGB565);
    lv_obj_add_event_cb(o,render,LV_EVENT_REFRESH,NULL);
    face_canvas_refresh(o);
    return o;
}
#endif

// Dusk has only two native sizes. A 16-bit offset for each scanline lets
// either renderer skip all rows outside the current refresh window.
static void dusk_span(const uint16_t *rows,int y,int left,int right,uint16_t *dst){
    const uint16_t *span=rows+rows[y];
    while(span[0]<=left)span+=2;
    while(left<right){
        int end=LV_MIN(right,span[0]);
        uint16_t color=span[1];
        while(left<end){*dst++=color;++left;}
        span+=2;
    }
}
#if LV_USE_CANVAS
static void render_landscape(lv_event_t *e){
    lv_draw_buf_t *buf=lv_canvas_get_draw_buf(lv_event_get_target_obj(e));
    int width=buf->header.w;
    const uint16_t *rows=width==W?dusk_full:dusk_small;
    for(int y=0;y<buf->header.h;y++)
        dusk_span(rows,y,0,width,(uint16_t*)(buf->data+y*buf->header.stride));
}
#endif

// If PSRAM is reserved for media, feed LVGL one clipped row at a time.
// S4.1 and the simulator both have a single software draw unit. It consumes
// the row before requesting another, even when a strip starts mid-run.
#define DUSK_IMAGE(cols,lines,rows) { \
    .header={.magic=LV_IMAGE_HEADER_MAGIC,.cf=LV_COLOR_FORMAT_RAW,.w=cols,.h=lines}, \
    .data_size=sizeof(rows),.data=(const uint8_t*)rows }
static const lv_image_dsc_t full=DUSK_IMAGE(W,380,dusk_full);
static const lv_image_dsc_t small=DUSK_IMAGE(194,168,dusk_small);
#undef DUSK_IMAGE
static lv_image_decoder_t *reader;
static lv_draw_buf_t *row;
static unsigned readers;

static lv_result_t dusk_info(lv_image_decoder_t *d,lv_image_decoder_dsc_t *s,lv_image_header_t *h){
    (void)d;
    if(s->src!=&full && s->src!=&small)return LV_RESULT_INVALID;
    *h=((const lv_image_dsc_t*)s->src)->header;
    h->cf=LV_COLOR_FORMAT_RGB565;
    return LV_RESULT_OK;
}
static lv_result_t dusk_open(lv_image_decoder_t *d,lv_image_decoder_dsc_t *s){
    (void)d;(void)s;
    return LV_RESULT_OK;
}
static lv_result_t dusk_read(lv_image_decoder_t *d,lv_image_decoder_dsc_t *s,
                             const lv_area_t *clip,lv_area_t *area){
    (void)d;
    int y=area->y1==LV_COORD_MIN?clip->y1:area->y1+1;
    if(y>clip->y2)return LV_RESULT_INVALID;
    if(!lv_draw_buf_reshape(row,LV_COLOR_FORMAT_RGB565,lv_area_get_width(clip),1,0))
        return LV_RESULT_INVALID;
    *area=(lv_area_t){clip->x1,y,clip->x2,y};
    dusk_span(s->src==&full?dusk_full:dusk_small,y,clip->x1,clip->x2+1,(uint16_t*)row->data);
    s->decoded=row;
    return LV_RESULT_OK;
}
static void dusk_close(lv_event_t *e){
    (void)e;
    if(--readers)return;
    lv_image_decoder_delete(reader);
    lv_draw_buf_destroy(row);
    reader=NULL;row=NULL;
}
void landscape(lv_obj_t *p,int x,int y,int width,int height){
    const lv_image_dsc_t *src=width==W?&full:&small;
    if(width!=src->header.w || height!=src->header.h)return;
#if LV_USE_CANVAS
    if(face_canvas(p,x,y,width,height,render_landscape))return;
#endif
    if(!reader){
        row=lv_draw_buf_create(W,1,LV_COLOR_FORMAT_RGB565,0);
        if(!row)return;
        reader=lv_image_decoder_create();
        if(!reader){lv_draw_buf_destroy(row);row=NULL;return;}
        lv_image_decoder_set_info_cb(reader,dusk_info);
        lv_image_decoder_set_open_cb(reader,dusk_open);
        lv_image_decoder_set_get_area_cb(reader,dusk_read);
    }
    ++readers;
    lv_obj_t *o=lv_image_create(p);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o,width,height);lv_obj_set_pos(o,x,y);
    lv_obj_remove_flag(o,LV_OBJ_FLAG_CLICKABLE|LV_OBJ_FLAG_SCROLLABLE);
    lv_image_set_src(o,src);
    lv_obj_add_event_cb(o,dusk_close,LV_EVENT_DELETE,NULL);
}
