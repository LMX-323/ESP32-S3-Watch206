// The input shield is also the compositor. It paints into LVGL's current
// RGB565 strip. No separate frame queue, driver writes or DMA ownership.
#include "face_canvas.h"
#include "src/misc/lv_area_private.h"
#include <stdlib.h>

#ifdef WATCH206_FRAME_TEST
static unsigned reused_pixels;
unsigned watch_reused_pixels(void){return reused_pixels;}
#endif

#if defined(WATCH206_SMOOTH) && !defined(WATCH206_DISABLE_COMPOSITOR) && \
    LV_COLOR_DEPTH == 16 && LV_USE_OS == LV_OS_NONE && LV_DRAW_SW_DRAW_UNIT_CNT == 1
#define SLIDE_CACHE 1

// A page can be painted through disjoint windows. A single "valid" bounding
// box would copy stale pixels from the gaps. One bit per pixel also supports
// the odd offsets of individual launcher tiles.
enum { ROW_WORDS=(W+31)/32, MAX_SLICES=1+4+SLIDE_TILES };
typedef struct {
    uint32_t same[H];
    uint32_t valid[H][ROW_WORDS];
    uint16_t pixels[H][W];
} slide_plane;
typedef struct {
    slide_plane *plane;
    lv_obj_t *obj;
    lv_area_t bounds;
    int dx,dy;      // display coordinates -> stationary source coordinates
    bool capture;
} slide_slice;
static struct {
    slide_plane *home,*sheet;
    bool enabled,moving,own_damage,rendering,composing,grid,landing,inside;
    unsigned count,first_tile;
    slide_slice part[MAX_SLICES];
    lv_area_t viewport;
    slide_tile tiles[SLIDE_TILES];
    struct {int pad,app;uint32_t tint;} key[SLIDE_TILES];
} raster;

#ifdef WATCH206_SIM_STATS
void sim_raster_work(unsigned cached,unsigned stored,unsigned cleared);
#define RASTER_WORK(a,b,c) sim_raster_work(a,b,c)
#elif defined(WATCH206_FRAME_TEST)
#define RASTER_WORK(a,b,c) (reused_pixels+=(a))
#else
#define RASTER_WORK(a,b,c) ((void)0)
#endif

static void plane_alloc(slide_plane **slot){
    if(*slot)return;
#ifdef WATCH206_SIM_STATS
    const char *only=getenv("WATCH206_SIM_PLANE");
    if(only && strcmp(only,slot==&raster.home?"home":"panel"))return;
#endif
    *slot=artwork_alloc(sizeof(slide_plane));
    if(*slot){
        memset((*slot)->valid,0,sizeof((*slot)->valid));
        memset((*slot)->same,0,sizeof((*slot)->same));
    }
}
static void plane_drop(slide_plane **slot){
    free(*slot);*slot=NULL;
}
static void raster_leave(void){
    raster.landing=false;
    // A parked face may change without any on-screen invalidation.
    if(asleep || current==HOME)plane_drop(&raster.home);
    if(asleep || current==CONTROL || current==LAUNCHER)plane_drop(&raster.sheet);
}
static void plane_dirty(slide_plane *p,int first,int last){
    if(!p)return;
    int lo=LV_MAX(0,first),hi=LV_MIN(H-1,last);
    if(lo<=hi){
        memset(p->valid[lo],0,(hi-lo+1)*sizeof(p->valid[0]));
        memset(&p->same[lo],0,(LV_MIN(H-1,hi+1)-lo+1)*sizeof(p->same[0]));
    }
}
// Once a row leaves the screen its widgets may change without generating
// visible LVGL damage. Forget it even if a finger later reverses the slide.
static void plane_clip(slide_plane *p,int from,int to){
    if(to<0 && to<from)plane_dirty(p,-from,-to-1);
    if(to>0 && to>from)plane_dirty(p,H-to,H-from-1);
}
// Twenty-pixel columns, with the 10px center gutter as its own column.
// A bit at y certifies byte-for-byte equality with row y-1, never a hash.
enum { STRIP_COLS=21 };
static inline int strip_x(int i){return i*20-(i>10?10:0);}
static void plane_compare(slide_plane *p,int row,int x,int end,const uint8_t *line,const uint8_t *prev){
    uint32_t same=0;
    for(int i=0;i<STRIP_COLS && strip_x(i+1)<=end;i++){
        int start=strip_x(i);
        if(start<x)continue;
        int off=2*(start-x);
        if(!memcmp(line+off,prev+off,2*(strip_x(i+1)-start)))same|=1u<<i;
    }
    p->same[row]|=same;
}
static inline uint32_t plane_mask(int left,int right,int w){
    uint32_t bits=UINT32_MAX;
    if(w==left/32)bits&=UINT32_MAX<<(left%32);
    if(w==right/32)bits&=UINT32_MAX>>(31-right%32);
    return bits;
}
static inline bool plane_hit(const slide_plane *p,int y,int left,int right){
    for(int w=left/32;w<=right/32;w++){
        uint32_t mask=plane_mask(left,right,w);
        if((p->valid[y][w]&mask)!=mask)return false;
    }
    return true;
}
static inline uint8_t *strip_at(lv_layer_t *l,int x,int y){
    return l->draw_buf->data+(y-l->buf_area.y1)*l->draw_buf->header.stride+
           (x-l->buf_area.x1)*2;
}
static void clear_box(lv_layer_t *l,int x1,int y1,int x2,int y2){
    if(x1>x2 || y1>y2)return;
    unsigned bytes=(x2-x1+1)*2;
    for(int y=y1;y<=y2;y++)memset(strip_at(l,x1,y),0,bytes);
    RASTER_WORK(0,0,(y2-y1+1)*(bytes/2));
}
// The atlas already includes black behind the glyphs. Wipe only uncovered
// gaps and cache misses, never all nine backgrounds before copying them.
static void grid_gaps(lv_layer_t *l){
    lv_area_t a;
    if(!lv_area_intersect(&a,&raster.viewport,&l->_clip_area))return;
    int x=a.x1,top=a.y1,bottom=top-1;
    for(unsigned i=raster.first_tile;i<raster.count;i++){
        lv_area_t t;
        if(!lv_area_intersect(&t,&a,&raster.part[i].bounds))continue;
        if(t.y1>bottom){
            clear_box(l,x,top,a.x2,bottom);
            clear_box(l,a.x1,bottom+1,a.x2,t.y1-1);
            x=a.x1;top=t.y1;bottom=t.y2;
        }
        clear_box(l,x,top,t.x1-1,bottom);
        x=t.x2+1;
    }
    clear_box(l,x,top,a.x2,bottom);
    clear_box(l,a.x1,bottom+1,a.x2,a.y2);
}
static void plane_capture(const slide_slice *s,lv_layer_t *l){
    lv_area_t a;
    if(!lv_area_intersect(&a,&s->bounds,&l->buf_area))return;
    int x=a.x1+s->dx,right=a.x2+s->dx;
    unsigned bytes=(right-x+1)*2;
    slide_plane *p=s->plane;
    for(int y=a.y1;y<=a.y2;y++){
        int row=y+s->dy;
        if(plane_hit(p,row,x,right))continue;
        const uint8_t *src=strip_at(l,a.x1,y);
        if(row && (!raster.grid || p==raster.home)){
            if(y>a.y1)plane_compare(p,row,x,right+1,src,strip_at(l,a.x1,y-1));
            else if(plane_hit(p,row-1,x,right))
                plane_compare(p,row,x,right+1,src,(const uint8_t *)&p->pixels[row-1][x]);
            // A panel enters from the top and can populate the lower
            // neighbor before the upper one.
            if(row+1<H && plane_hit(p,row+1,x,right))
                plane_compare(p,row+1,x,right+1,src,(const uint8_t *)&p->pixels[row+1][x]);
        }
        memcpy(&p->pixels[row][x],src,bytes);
        for(int w=x/32;w<=right/32;w++)p->valid[row][w]|=plane_mask(x,right,w);
        RASTER_WORK(0,bytes/2,0);
    }
}
// Render missing scanlines in their actual place, with native LVGL text,
// corner coverage, clipping and color conversion. No first-touch snapshot.
static bool plane_draw(const slide_slice *s,lv_layer_t *l){
    lv_area_t clip=l->_clip_area,a;
    if(!lv_area_intersect(&a,&s->bounds,&clip))return false;
    const slide_plane *p=s->plane;
    if(!p){
        l->_clip_area=a;
        lv_obj_redraw(l,s->obj);
        l->_clip_area=clip;
        return false;
    }
    int x=a.x1+s->dx,right=a.x2+s->dx;
    bool save=false;
    for(int y=a.y1;y<=a.y2;){
        int first=y;
        if(plane_hit(p,y+s->dy,x,right)){
            unsigned bytes=(right-x+1)*2;
            do{
                memcpy(strip_at(l,a.x1,y),&p->pixels[y+s->dy][x],bytes);
                ++y;
            }while(y<=a.y2 && plane_hit(p,y+s->dy,x,right));
            RASTER_WORK((y-first)*(bytes/2),0,0);
        }else{
            do{++y;}while(y<=a.y2 && !plane_hit(p,y+s->dy,x,right));
            if(raster.grid && s>=&raster.part[raster.first_tile])
                clear_box(l,a.x1,first,a.x2,y-1);
            l->_clip_area=(lv_area_t){a.x1,first,a.x2,y-1};
            lv_obj_redraw(l,s->obj);
            save=true;
        }
    }
    l->_clip_area=clip;
    return save;
}

static void raster_add(slide_plane *p,lv_obj_t *obj,lv_area_t bounds,int dx,int dy){
    if(bounds.y2<0 || bounds.y1>=H || bounds.x2<bounds.x1 || bounds.y2<bounds.y1)return;
    raster.part[raster.count++]=(slide_slice){p,obj,bounds,dx,dy,false};
}
static void raster_grid(lv_obj_t *obj,lv_area_t box,int count){
    lv_area_t v=raster.viewport;
    // The four static strips outside the grid include the live status bar
    // and the scroll indicator. The unused center of the same allocation
    // is a tightly packed atlas for nine individually moving cells.
    slide_plane *p=raster.sheet;
    raster_add(p,obj,(lv_area_t){0,box.y1,W-1,v.y1-1},0,-box.y1);
    raster_add(p,obj,(lv_area_t){0,v.y2+1,W-1,box.y2},0,-box.y1);
    raster_add(p,obj,(lv_area_t){0,v.y1,v.x1-1,v.y2},0,-box.y1);
    raster_add(p,obj,(lv_area_t){v.x2+1,v.y1,W-1,v.y2},0,-box.y1);
    raster.first_tile=raster.count;
    for(int i=0;i<count;i++){
        const slide_tile *t=&raster.tiles[i];
        int x=v.x1+(i%3)*SLIDE_TILE_WIDTH;
        int y=v.y1-box.y1+(i/3)*SLIDE_TILE_HEIGHT;
        if(t->app!=raster.key[i].app){
            plane_dirty(p,y,y+SLIDE_TILE_HEIGHT-1);
        }else if(t->pad!=raster.key[i].pad || t->tint!=raster.key[i].tint){
            // Only the 74px disc changes size. The native caption is stable.
            // All three cells in a row share the same motion curve.
            plane_dirty(p,y+6,y+79);
        }
        raster.key[i].pad=t->pad;raster.key[i].app=t->app;raster.key[i].tint=t->tint;
        lv_area_t a;
        if(lv_area_intersect(&a,&v,&t->ink))
            raster_add(p,t->obj,a,x-t->ink.x1,y-t->ink.y1);
    }
}
static void raster_plan(void){
    raster.composing=raster.grid=false;
    raster.count=0;
    if(asleep || !root || alert_active() || reveal_page.page)return;
    lv_obj_t *front=lv_obj_get_child(lv_screen_active(),-1);
    if(!raster.moving && !raster.landing){
        // Prime the active face from its ordinary paints. The screen draw
        // hook runs before brightness, notifications and other top layers.
        if(slide.shield || drag.offset || front!=root || lv_obj_get_x(root) || lv_obj_get_y(root) ||
           lv_obj_has_flag(root,LV_OBJ_FLAG_HIDDEN))return;
        slide_plane **slot=current==HOME?&raster.home:current==CONTROL?&raster.sheet:NULL;
        if(!slot)return;
        plane_alloc(slot);
        if(*slot){
            raster_add(*slot,root,(lv_area_t){0,0,W-1,H-1},0,0);
            raster.part[0].capture=true;
        }
        return;
    }
    lv_area_t b;
    lv_obj_t *panel=raster.landing?root:slide.panel;
    lv_obj_get_coords(panel,&b);
    if(b.x1 || b.x2!=W-1 || lv_area_get_height(&b)!=H)return;
    if(raster.landing){
        if(slide.shield || front!=root || b.y1 || drag.offset)return;
        if(current==HOME){
            raster.composing=raster.home!=NULL;
            if(raster.composing)raster_add(raster.home,root,b,0,0);
            return;
        }
        if(current!=slide.page || !raster.sheet)return;
    }else{
        if(front!=slide.shield)return;
        lv_area_t h;lv_obj_get_coords(slide.home,&h);
        if(h.x1 || h.x2!=W-1 || lv_area_get_height(&h)!=H || LV_ABS(h.y1-b.y1)!=H)return;
        raster_add(raster.home,slide.home,h,0,-h.y1);
    }
    raster.composing=true;
    if(slide.page==LAUNCHER && raster.sheet){
        int count=deck_slide_tiles(&raster.viewport,raster.tiles);
        lv_area_t v=raster.viewport;
        if(count && lv_area_get_width(&v)>=SLIDE_TILE_WIDTH*3 &&
           lv_area_get_height(&v)>=SLIDE_TILE_HEIGHT*3 && v.x1>=0 && v.x2<W &&
           v.y1>=b.y1 && v.y2<=b.y2){
            raster.grid=true;
            raster_grid(panel,b,count);
            return;
        }
        // A scrolling/reordered grid must keep its original feathering.
        plane_drop(&raster.sheet);
    }
    raster_add(raster.sheet,panel,b,0,-b.y1);
}
static void raster_cover(lv_event_t *e){
    // LVGL starts a cover check with COVER. The shield now supplies the
    // entire strip, including the black background between moving tiles.
    if(raster.composing)lv_event_stop_processing(e);
}
static void raster_draw(lv_event_t *e){
    if(!raster.composing || raster.inside ||
       lv_event_get_target_obj(e)!=(raster.landing?root:slide.shield))return;
    lv_layer_t *l=lv_event_get_layer(e);
    raster.inside=true;
    if(raster.grid)grid_gaps(l);
    for(unsigned i=0;i<raster.count;i++){
        slide_slice *s=&raster.part[i];
        s->capture=plane_draw(s,l);
    }
    raster.inside=false;
    if(raster.landing){
        // The gesture has committed before its last paint. Draw that strip
        // from the same atlas, suppressing the root's normal second paint.
        // lv_obj_redraw restores the clip when returning to its parent.
        l->_clip_area=(lv_area_t){0,0,-1,-1};
        lv_event_stop_processing(e);
    }
}
static void raster_begin(void){
    raster.landing=false;
    if(!raster.enabled)return;
    if(drag.horizontal || (slide.page!=CONTROL && slide.page!=LAUNCHER)){
        plane_drop(&raster.home);
        return;
    }
    if(current==HOME)plane_drop(&raster.sheet);
    else plane_drop(&raster.home);
    plane_alloc(&raster.home);
    plane_alloc(&raster.sheet);
    if(!raster.home && !raster.sheet)return;
    raster.moving=true;
    lv_obj_add_event_cb(slide.shield,raster_cover,LV_EVENT_COVER_CHECK|LV_EVENT_PREPROCESS,NULL);
}
static void raster_end(bool commit){
    if(!raster.moving)return;
    raster.moving=raster.composing=false;
    raster.count=0;
    if(current==HOME && !commit)plane_drop(&raster.sheet);
    if(current!=HOME && !commit)plane_drop(&raster.home);
}
static void raster_dirty(const lv_area_t *a){
    // get_max_row() also asks the display to round probe rectangles during
    // rendering. Those are not changes to an object's content.
    if(raster.rendering || raster.own_damage)return;
    if(raster.moving){
        int h=lv_obj_get_y(slide.home),b=lv_obj_get_y(slide.panel);
        plane_dirty(raster.home,a->y1-h,a->y2-h);
        if(slide.page==CONTROL)plane_dirty(raster.sheet,a->y1-b,a->y2-b);
        else if(a->y2>=b && a->y1<b+H)plane_dirty(raster.sheet,0,H-1);
    }else if(!slide.shield){
        if(current==HOME)plane_dirty(raster.home,a->y1,a->y2);
        if(current==CONTROL)plane_dirty(raster.sheet,a->y1,a->y2);
        // The atlas has its own app/tint/geometry keys. The status bar
        // and scroll indicator outside the viewport are in page space.
        if(current==LAUNCHER && raster.sheet){
            lv_area_t v=raster.viewport;
            if(a->y1<v.y1 || a->y2>v.y2 || a->x1<v.x1 || a->x2>v.x2)
                plane_dirty(raster.sheet,a->y1,a->y2);
        }
    }
}
static void raster_event(lv_event_t *e){
    switch(lv_event_get_code(e)){
    case LV_EVENT_INVALIDATE_AREA:raster_dirty(lv_event_get_param(e));break;
    case LV_EVENT_RENDER_START:
#ifdef WATCH206_FRAME_TEST
        reused_pixels=0;
#endif
        raster.rendering=true;raster_plan();break;
    case LV_EVENT_RENDER_READY:
        raster.rendering=raster.composing=raster.landing=false;
        raster.count=0;
        break;
    case LV_EVENT_DRAW_POST:{
        lv_layer_t *layer=lv_event_get_layer(e);
        if(!raster.rendering || layer->color_format!=LV_COLOR_FORMAT_RGB565)break;
        // Only the single synchronous software draw unit is supported.
        // Drain queued masks before reading a strip. The driver hasn't yet
        // swapped RGB565 bytes or submitted this buffer to DMA.
        for(unsigned i=0;i<raster.count;i++){
            const slide_slice *s=&raster.part[i];
            if(!s->capture)continue;
            while(layer->draw_task_head)lv_draw_dispatch();
            plane_capture(s,layer);
        }
        break;
    }
    default:break;
    }
}
static void raster_init(void){
#ifdef WATCH206_SIM_STATS
    if(getenv("WATCH206_SIM_NO_COMPOSITOR"))return;
#endif
    lv_display_t *d=lv_display_get_default();
    if(lv_display_get_color_format(d)!=LV_COLOR_FORMAT_RGB565 ||
       lv_display_get_render_mode(d)!=LV_DISPLAY_RENDER_MODE_PARTIAL ||
       lv_display_get_horizontal_resolution(d)!=W || lv_display_get_vertical_resolution(d)!=H)return;
    raster.enabled=true;
    lv_display_add_event_cb(d,raster_event,LV_EVENT_INVALIDATE_AREA,NULL);
    lv_display_add_event_cb(d,raster_event,LV_EVENT_RENDER_START,NULL);
    lv_display_add_event_cb(d,raster_event,LV_EVENT_RENDER_READY,NULL);
    lv_obj_add_event_cb(lv_screen_active(),raster_event,LV_EVENT_DRAW_POST,NULL);
}
#else
static void raster_init(void){}
static void raster_begin(void){}
static void raster_end(bool commit){(void)commit;}
static void raster_leave(void){}
#endif

#ifdef WATCH206_FRAME_TEST
bool watch_compositor_enabled(void){
#ifdef SLIDE_CACHE
    return raster.enabled;
#else
    return false;
#endif
}
#endif
