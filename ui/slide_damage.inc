// Both pages are black outside their content. Moving a 410 x 502 root
// normally dirties the entire panel, even on a mostly empty watch face.
// Bound ink at both ends of the step. The three levels of an unfolding
// launcher are clipped by their respective containers. The fixed array
// is local to a single frame and overflows safely to a full refresh.
enum { DAMAGE_LIMIT=18 };
typedef struct {
    lv_area_t area[DAMAGE_LIMIT];
    unsigned count;
} slide_damage;

static void damage_add(slide_damage *d,lv_area_t a){
    a.x1=LV_MAX(0,a.x1)&~1;a.y1=LV_MAX(0,a.y1)&~1;
    a.x2=LV_MIN(W-1,a.x2)|1;a.y2=LV_MIN(H-1,a.y2)|1;
    if(a.x1>a.x2 || a.y1>a.y2)return;
    // An extra window has a setup cost. Merge nearby bands even when a
    // thin black gap remains, but don't fill a large empty corner.
    for(unsigned i=0;i<d->count;){
        lv_area_t b=d->area[i];
        lv_area_t u={LV_MIN(a.x1,b.x1),LV_MIN(a.y1,b.y1),
                     LV_MAX(a.x2,b.x2),LV_MAX(a.y2,b.y2)};
        if(lv_area_get_size(&u)>lv_area_get_size(&a)+lv_area_get_size(&b)+2100){
            i++;continue;
        }
        d->area[i]=d->area[--d->count];a=u;i=0;
    }
    if(d->count==sizeof d->area/sizeof d->area[0]){
        d->count=0;a=(lv_area_t){0,0,W-1,H-1};
    }
    d->area[d->count++]=a;
}
static void damage_children(slide_damage *d,lv_obj_t *page,lv_area_t bounds){
    unsigned count=lv_obj_get_child_count(page);
    for(unsigned i=0;i<count;i++){
        lv_obj_t *child=lv_obj_get_child(page,i);
        if(lv_obj_has_flag_any(child,LV_OBJ_FLAG_HIDDEN|UI_HIT_ONLY))continue;
        lv_area_t a;lv_obj_get_coords(child,&a);
        if(slide.shield && slide.page==CARDS)deck_ink(child,&a,slide.near_only);
        a.x1=LV_MAX(a.x1,bounds.x1);a.x2=LV_MIN(a.x2,bounds.x2);
        a.y1=LV_MAX(a.y1,bounds.y1);a.y2=LV_MIN(a.y2,bounds.y2);
        if(a.x1>a.x2 || a.y1>a.y2)continue;
        if(lv_obj_has_flag(child,UI_SPARSE))damage_children(d,child,a);
        else damage_add(d,a);
    }
}
static void damage_pages(slide_damage *d){
    lv_area_t a;
    lv_obj_get_coords(slide.home,&a);damage_children(d,slide.home,a);
    lv_obj_get_coords(slide.panel,&a);damage_children(d,slide.panel,a);
}
static void refresh_damage(const slide_damage *d){
    lv_obj_t *screen=lv_screen_active();
    for(unsigned i=0;i<d->count;i++)lv_obj_invalidate_area(screen,&d->area[i]);
}
static void slide_place(lv_obj_t *obj,int offset){
    int x=drag.horizontal?offset:0,y=drag.horizontal?0:offset;
    // Match the live coordinates and the layout constraints immediately.
    // The next layout pass will then be a no-op for these roots.
    lv_obj_set_pos(obj,x,y);
    lv_obj_move_to(obj,x,y);
}
