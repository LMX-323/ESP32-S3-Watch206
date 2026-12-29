// Keep glyphs and labels at native resolution. Changing the background
// rectangle's inset does not create a transformed LVGL layer.
unsigned launcher_color(watch_page page){
    lv_color_t tint=lv_color_mix(C(registry[page].color),C(0x10151b),50);
    return lv_color_to_u32(tint)&0xffffff;
}
static void tile_pressure(void *o,int32_t value){
    watch_page id=(watch_page)(intptr_t)lv_obj_get_user_data(o);
    int pad=(value+(value<0?-12:12))/25;
    if(lv_obj_get_style_transform_width(o,0)==pad)return;
    perf_num(o,LV_STYLE_TRANSFORM_WIDTH,pad);
    perf_num(o,LV_STYLE_TRANSFORM_HEIGHT,pad);
    lv_color_t shade=lv_color_mix(C(registry[id].color),C(launcher_color(id)),LV_ABS(pad)*12);
    lv_obj_set_style_bg_color(o,shade,0);
}
static void press_tile(lv_obj_t *item,int target){
    lv_obj_t *tile=lv_obj_get_child(item,0);
    lv_anim_t *a=lv_anim_get(tile,tile_pressure);
    int start=a?a->current_value:25*lv_obj_get_style_transform_width(tile,0);
    animate_ui(tile,tile_pressure,start,target,target<0?62:155);
}
static void release_tile(void){
    if(view.pressed)press_tile(view.pressed,0);
    view.pressed=NULL;
}
static void reset_tile(lv_obj_t *item){
    lv_obj_t *tile=lv_obj_get_child(item,0);
    lv_anim_delete(tile,tile_pressure);
    tile_pressure(tile,0);
}
static int grid_x(int i,int inset){
    int x=item_x(i);
    return x+(x<127?inset:x>127?-inset:0);
}
// Distance into the screen drives each row. These are absolute positions,
// so pausing and reversing a swipe retraces the same arc without a timer.
void deck_entrance(int progress){
    if(!view.grid || view.entrance==progress || (watch_current()!=LAUNCHER && !preview_status.bar))return;
    if(view.entrance==1000 && watch_current()==LAUNCHER){
        for(int i=0;i<view.n;i++){
            lv_obj_t *tile=lv_obj_get_child(view.item[i],0);
            if(lv_anim_delete(tile,tile_pressure) || view.pressed==view.item[i])tile_pressure(tile,0);
        }
        view.pressed=NULL;
    }
    view.entrance=progress;
    for(int first=0;first<view.n;first+=3){
        int y=item_y(first)-view.position;
        if(y+GRID_HEIGHT<=0 || y>=GRID_VIEW)continue;
        int start=LV_CLAMP(0,(y+57)*1000/H,700);
        int u=motion_sample(1000,0,progress-start,LV_MIN(470,1000-start),-750);
        int spread=(u*18+500)/1000,lift=(u*20+500)/1000,pad=-(u*5+500)/1000;
        for(int i=first;i<LV_MIN(first+3,view.n);i++){
            lv_obj_t *p=view.item[i],*tile=lv_obj_get_child(p,0);
            int edge=(lv_obj_get_style_recolor_opa(p,0)+5)/11;
            int x=grid_x(i,edge+spread),target_y=item_y(i)+lift;
            lv_obj_set_pos(p,x,target_y);
            lv_obj_move_to(p,x,target_y);
            perf_num(tile,LV_STYLE_TRANSFORM_WIDTH,pad);
            perf_num(tile,LV_STYLE_TRANSFORM_HEIGHT,pad);
        }
    }
}
// Keep a stable order for the entire swipe, even for cells outside the
// display. Partly scrolled rows use the original feathered LVGL renderer.
int deck_slide_tiles(lv_area_t *viewport,slide_tile *tiles){
    if(!view.grid || !view.list || view.held>=0 || view.pressed ||
       view.position%GRID_PITCH || lv_obj_get_y(view.rail)!=-view.position)return 0;
    lv_obj_get_coords(view.list,viewport);
    int count=0;
    for(int i=0;i<view.n;i++){
        int y=item_y(i)-view.position;
        if(y<0 || y>=GRID_VIEW)continue;
        lv_obj_t *obj=view.item[i],*disc=lv_obj_get_child(obj,0);
        if(count>=SLIDE_TILES || lv_obj_get_style_recolor_opa(obj,0) ||
           lv_obj_has_flag(obj,LV_OBJ_FLAG_HIDDEN))return 0;
        slide_tile *t=&tiles[count++];
        t->obj=obj;
        lv_obj_get_coords(obj,&t->ink);
        t->ink.x1+=GRID_INSET;t->ink.x2-=GRID_INSET;
        if(lv_area_get_width(&t->ink)!=SLIDE_TILE_WIDTH ||
           lv_area_get_height(&t->ink)!=SLIDE_TILE_HEIGHT)return 0;
        // The strip compositor walks non-overlapping rows in paint order.
        if(count>1){
            const lv_area_t *prev=&tiles[count-2].ink;
            if((count-1)%3 ? (t->ink.y1!=prev->y1 || t->ink.x1<=prev->x2)
                           : t->ink.y1<=prev->y2)return 0;
        }
        t->pad=lv_obj_get_style_transform_width(disc,0);
        t->app=(int)(intptr_t)lv_obj_get_user_data(disc);
        t->tint=lv_color_to_u32(lv_obj_get_style_bg_color(disc,0));
    }
    return count;
}
// Fade into black on the rounded edges using solid recolored ink, not a
// per-pixel alpha layer. Only cells crossing the two edges change shape.
static void edge_depth(int i,bool moved){
    int h=view.grid?GRID_HEIGHT:99,port=view.grid?GRID_VIEW:CARD_VIEW;
    int y=item_y(i)-view.position;
    int cut=LV_CLAMP(0,LV_MAX(-y,y+h-port),h);
    int depth=cut*cut*(3*h-2*cut)*155/(h*h*h);
    lv_obj_t *p=view.item[i];
    if(lv_obj_get_style_recolor_opa(p,0)!=depth)perf_num(p,LV_STYLE_RECOLOR_OPA,depth);
    else if(!moved)return;
    int inset=(depth+5)/11;
    if(view.grid)lv_obj_set_x(p,grid_x(i,inset));
    else{
        lv_obj_set_x(p,inset);
        lv_obj_set_width(p,370-2*inset);
        lv_obj_set_x(view.value[i],202-2*inset);
    }
}
// Ease cropped rows into the glass. At a snapped row the edges are clear
// and this hook submits no draw tasks. Use the actual rail so frozen pages
// never depend on the active deck's state.
static void feather_rows(lv_event_t *e){
    lv_obj_t *port=lv_event_get_target_obj(e),*rail=lv_obj_get_child(port,0);
    if(!rail)return;
    int pitch=(int)(intptr_t)lv_event_get_user_data(e);
    int t=LV_ABS(lv_obj_get_y(rail))%pitch;
    if(!t)return;
    enum { EDGE=20 };
    lv_layer_t *l=lv_event_get_layer(e);
    lv_area_t a;lv_obj_get_coords(port,&a);
    bool top=l->_clip_area.y1<a.y1+EDGE,bottom=l->_clip_area.y2>a.y2-EDGE;
    if(!top && !bottom)return;
    lv_draw_rect_dsc_t d;lv_draw_rect_dsc_init(&d);
    d.bg_opa=motion_sample(0,255,LV_MIN(t,pitch-t),EDGE,190);
    d.bg_grad.dir=LV_GRAD_DIR_VER;
    d.bg_grad.stops[0].color=d.bg_grad.stops[1].color=C(0);
    if(top){
        lv_area_t band={a.x1,a.y1,a.x2,a.y1+EDGE-1};
        d.bg_grad.stops[0].opa=LV_OPA_COVER;d.bg_grad.stops[1].opa=0;
        lv_draw_rect(l,&d,&band);
    }
    if(bottom){
        lv_area_t band={a.x1,a.y2-EDGE+1,a.x2,a.y2};
        d.bg_grad.stops[0].opa=0;d.bg_grad.stops[1].opa=LV_OPA_COVER;
        lv_draw_rect(l,&d,&band);
    }
}
// A vertical scroll moves the same three columns at both ends of a step.
// Keep each column contiguous for DMA while skipping the black gutters
// and the empty corners alongside the last, centred icon.
static void grid_ink(lv_area_t *bands){
    lv_area_t port;lv_obj_get_coords(view.list,&port);
    for(int i=0;i<view.n;i++){
        lv_area_t a;lv_obj_get_coords(view.item[i],&a);
        a.y1=LV_MAX(a.y1,port.y1);a.y2=LV_MIN(a.y2,port.y2);
        if(a.y1>a.y2)continue;
        a.x1+=GRID_INSET;a.x2-=GRID_INSET;
        lv_area_t *b=&bands[item_x(i)/127];
        if(b->y1>b->y2)*b=a;
        else{
            b->x1=LV_MIN(b->x1,a.x1);b->x2=LV_MAX(b->x2,a.x2);
            b->y1=LV_MIN(b->y1,a.y1);b->y2=LV_MAX(b->y2,a.y2);
        }
    }
}
static void scroll_grid(int pos){
    lv_area_t bands[3]={{0,0,0,-1},{0,0,0,-1},{0,0,0,-1}};
    grid_ink(bands);
    lv_display_t *display=lv_obj_get_display(view.list);
    lv_display_enable_invalidation(display,false);
    lv_obj_set_y(view.rail,-pos);
    lv_obj_move_to(view.rail,0,-pos);
    for(int i=0;i<view.n;i++){
        lv_obj_t *p=view.item[i];
        edge_depth(i,false);
        int x=lv_obj_get_style_x(p,0)+lv_obj_get_style_translate_x(p,0);
        if(x!=lv_obj_get_x(p))lv_obj_move_to(p,x,lv_obj_get_y(p));
    }
    lv_display_enable_invalidation(display,true);
    grid_ink(bands);
    for(int i=0;i<3;i++)if(bands[i].y1<=bands[i].y2)
        lv_obj_invalidate_area(view.list,&bands[i]);
}
static void place(void *o,int32_t pos){
    (void)o;
    if(view.position==pos)return;
    view.position=pos;
    int bounded=LV_CLAMP(0,pos,view.limit);
    if(view.grid)grid_y=bounded;
    else scroll_y=bounded;
    if(view.thumb){
        int squash=LV_ABS(pos-bounded)/2;
        lv_obj_set_height(view.thumb,48-squash);
        lv_obj_set_y(view.thumb,198+bounded*60/view.limit+(pos>bounded?squash:0));
    }
    if(view.grid && view.held<0)scroll_grid(pos);
    else{
        lv_obj_set_y(view.rail,-pos);
        for(int i=0;i<view.n;i++)if(i!=view.held)edge_depth(i,false);
    }
}
static int nearest_row(int pos){
    int pitch=view.grid?GRID_PITCH:CARD_PITCH;
    return (LV_CLAMP(0,pos,view.limit)+pitch/2)/pitch*pitch;
}
static void snap_row(int velocity){
    int pos=view.position;
    int lookahead=100+LV_MIN(1600,LV_ABS(velocity))/32;
    int target=nearest_row(pos+LV_CLAMP(-220,velocity*lookahead/1000,220));
    int delta=target-pos;
    if(!delta)return;
    int ms=LV_MIN(280,144+LV_ABS(delta)*2/3);
    int limit=LV_ABS(delta)*3;
    int tangent=LV_CLAMP(-limit,velocity*motion_duration(ms)/1000,limit);
    if((tangent<0)!=(delta<0))tangent=0;
    if(!tangent && (pos<0 || pos>view.limit))tangent=delta;
    animate_from(view.list,place,pos,target,ms,tangent,NULL);
}
// Drag the entire rail with one position change. At its ends, resistance
// approaches a 38 px limit. Recover the pre-resistance coordinate on a catch.
enum { STRETCH=38 };
static void catch_scroll(void){
    view.brake=false;
    lv_anim_t *flight=lv_anim_get(view.list,place);
    if(flight){
        int target=flight->end_value;
        lv_anim_delete(view.list,place);
        // A rounded endpoint can precede the completion callback by a frame.
        // Tapping an icon which has visibly settled should activate it.
        if(LV_ABS(target-view.position)<=1)place(NULL,target);
        else view.brake=true;
    }
    int pos=view.position,bounded=LV_CLAMP(0,pos,view.limit),d=pos-bounded;
    int divisor=LV_MAX(1,STRETCH-LV_ABS(d));
    int extra=(LV_ABS(d)*2*STRETCH+divisor-1)/divisor;
    view.start=bounded+(d<0?-extra:extra);
    view.engaged=true;
}
bool launcher_begin(void){
    // Touching the status bar or the bottom gesture strip should not strand
    // a list between two rows. Defer catching it until an actual drag there.
    lv_obj_t *hit=lv_indev_get_active_obj();
    view.engaged=view.brake=false;
    if(hit==view.list || (hit && lv_obj_get_parent(hit)==view.rail))catch_scroll();
    return view.grid && view.position==0;
}
void launcher_scroll(int dy,bool release,int speed){
    if(!view.n)return;
    if(!view.engaged)catch_scroll();
    release_tile();
    int pos=view.start-dy,bounded=LV_CLAMP(0,pos,view.limit),d=pos-bounded;
    place(NULL,bounded+d*STRETCH/(2*STRETCH+LV_ABS(d)));
    if(release)snap_row(-speed);
}
static void stop_on_tap(lv_event_t *e){
    (void)e;
    if(!view.brake || gesture_cancelled())return;
    gesture_block();
    snap_row(0);
}

static void shift_x(void *o,int32_t x){perf_num(o,LV_STYLE_TRANSLATE_X,x);}
static void shift_y(void *o,int32_t y){perf_num(o,LV_STYLE_TRANSLATE_Y,y);}
// Keep the row under the finger on its exact track. Its neighbours travel
// half a gutter behind, the rest wait a full gutter and then catch up.
// Derive all three offsets from distance so reversing is continuous.
void deck_lead(int y){
    view.lead=-1;
    if(!view.n || view.held>=0 || lv_anim_get(view.list,place))return;
    for(int i=0;i<view.n;i++)
        if(lv_anim_get(view.item[i],shift_x) || lv_anim_get(view.item[i],shift_y))return;
    int row=(LV_CLAMP(0,y-57,CARD_VIEW-1)+view.position-view.top)/CARD_PITCH;
    view.lead=LV_CLAMP(0,row,view.n-1);
}
static void follow_x(lv_obj_t *o,int x){
    lv_obj_set_x(o,x);
    lv_obj_move_to(o,x,lv_obj_get_y(o));
}
void deck_follow(int distance){
    if(view.lead<0)return;
    int lag=distance<CARD_LEAD?distance:motion_sample(CARD_LEAD,0,distance-CARD_LEAD,246,0);
    if(lag==view.lag)return;
    // Open a gutter only for the duration of the fan. Keeping that padding
    // on a scrolling rail would send 8,580 empty pixels on every step.
    if(!view.lag || !lag){
        int w=370+(lag?CARD_LEAD:0);
        lv_obj_set_width(view.list,w);lv_obj_refr_size(view.list);
        lv_obj_set_width(view.rail,w);lv_obj_refr_size(view.rail);
    }
    follow_x(view.list,CARD_LEAD-lag);
    for(int i=LV_MAX(0,view.lead-1);i<=LV_MIN(view.n-1,view.lead+1);i++){
        int divisor=i==view.lead?1:2;
        lv_obj_t *card=view.item[i];
        follow_x(card,lv_obj_get_x(card)-view.lag/divisor+lag/divisor);
    }
    view.lag=lag;
}
void deck_ink(lv_obj_t *child,lv_area_t *a,bool near_only){
    if(child!=view.list)return;
    if(view.lag)a->x2-=CARD_LEAD-view.lag;
    if(view.lead<0 || !near_only)return;
    int y=a->y1+item_y(view.lead)-view.position;
    a->y1=LV_MAX(a->y1,y-CARD_PITCH);
    a->y2=LV_MIN(a->y2,y+CARD_PITCH+98);
}
// In a row-major grid the first and last columns are neighbours. Let the
// wrapping icon cross the clipped side of the rail instead of sweeping
// diagonally through the labels of both occupied rows.
enum { WRAP=135 };
static void wrap_column(void *o,int32_t distance){
    int sign=distance<0?-1:1;
    bool before=LV_ABS(distance)>WRAP;
    shift_x(o,before?sign*4*WRAP-distance:-distance);
    shift_y(o,before?-sign*GRID_PITCH:0);
}
static void place_item(int i,bool animate){
    lv_obj_t *p=view.item[i];
    int x=lv_obj_get_style_x(p,0)+lv_obj_get_style_translate_x(p,0);
    int y=lv_obj_get_style_y(p,0)+lv_obj_get_style_translate_y(p,0);
    lv_obj_set_pos(p,item_x(i),item_y(i));
    edge_depth(i,true);
    // Retarget from the currently displayed position if the finger changes
    // direction before neighbouring icons have finished trading places.
    x-=lv_obj_get_style_x(p,0);
    y-=item_y(i);
    lv_anim_delete(p,wrap_column);
    if(animate && view.grid && view.held>=0 && LV_ABS(x)>190 && LV_ABS(y)==GRID_PITCH){
        lv_anim_delete(p,shift_x);
        lv_anim_delete(p,shift_y);
        int distance=(x<0?-1:1)*4*WRAP-x;
        animate_from(p,wrap_column,distance,0,215,0,NULL);
        return;
    }
    animate_ui(p,shift_x,animate?x:0,0,185);
    animate_ui(p,shift_y,animate?y:0,0,185);
}
static void exchange(lv_obj_t **a,lv_obj_t **b){lv_obj_t *swap=*a;*a=*b;*b=swap;}
static void move_held(int to,bool animate){
    uint8_t *order=view.grid?grid_order:deck.cards;
    while(view.held!=to){
        int i=view.held,j=i+(to>i?1:-1),a=view.slot[i],b=view.slot[j];
        uint8_t tmp=order[a];order[a]=order[b];order[b]=tmp;
        exchange(&view.item[i],&view.item[j]);
        exchange(&view.value[i],&view.value[j]);
        exchange(&view.sub[i],&view.sub[j]);
        view.held=j;
        place_item(i,animate);
    }
}
static void finish_reorder(bool commit){
    if(view.held<0)return;
    if(!commit)move_held(view.picked,false);
    int i=view.held;
    view.held=-1;
    lv_obj_t *p=view.item[i];
    if(view.grid){
        if(commit)press_tile(p,0);
        else reset_tile(p);
    }
    else perf_num(p,LV_STYLE_OUTLINE_WIDTH,0);
    place_item(i,commit);
    if(commit){
        snap_row(0);
        if(i!=view.picked)commit_order();
    }
}
void launcher_cancel(void){
    if(!view.list)return;
    int restore=nearest_row(view.held>=0?view.start:view.position);
    if(view.pressed)reset_tile(view.pressed);
    view.pressed=NULL;
    finish_reorder(false);
    lv_anim_delete(view.list,place);
    place(NULL,restore);
    view.engaged=view.brake=false;
}
static void reorder(lv_event_t *e){
    lv_event_code_t code=lv_event_get_code(e);
    if(code!=LV_EVENT_PRESSED && code!=LV_EVENT_PRESSING && code!=LV_EVENT_RELEASED &&
       code!=LV_EVENT_LONG_PRESSED && code!=LV_EVENT_PRESS_LOST && code!=LV_EVENT_INDEV_RESET)return;
    lv_obj_t *obj=lv_event_get_current_target_obj(e);
    int i=0;while(i<view.n && view.item[i]!=obj)i++;
    if(i==view.n)return;
    if(code==LV_EVENT_PRESS_LOST || code==LV_EVENT_INDEV_RESET){
        launcher_cancel();
        return;
    }
    if(!lv_indev_active())return;
    lv_point_t pt;lv_indev_get_point(lv_indev_active(),&pt);
    int y=pt.y-57;
    if(code==LV_EVENT_PRESSED){
        if(view.grid && !lv_anim_get(view.list,place)){
            view.pressed=obj;
            press_tile(obj,-100);
        }
        return;
    }
    if(code==LV_EVENT_LONG_PRESSED){
        if(gesture_cancelled() || view.brake)return;
        gesture_block();
        view.picked=view.held=i;
        view.offset_x=pt.x-20-lv_obj_get_x(obj);
        view.offset_y=y+view.position-lv_obj_get_y(obj);
        view.moved_at=lv_tick_get();
        view.carry=0;
        view.pressed=NULL;
        lv_obj_move_foreground(obj);
        perf_num(obj,LV_STYLE_RECOLOR_OPA,0);
        if(view.grid)press_tile(obj,125);
        else{
            lv_obj_set_width(obj,370);
            lv_obj_set_x(view.value[i],202);
            lv_obj_set_style_outline_color(obj,C(accent_color()),0);
            perf_num(obj,LV_STYLE_OUTLINE_PAD,-2);
            perf_num(obj,LV_STYLE_OUTLINE_WIDTH,2);
        }
        return;
    }
    if(code==LV_EVENT_RELEASED){
        release_tile();
        finish_reorder(true);
        return;
    }
    if(view.held<0){
        if(gesture_cancelled())release_tile();
        return;
    }
    // Edge auto-scroll is measured in pixels per second, independent of
    // whether the display managed a 16 ms or a 32 ms input interval.
    uint32_t now=lv_tick_get();
    int dt=(int)LV_MIN(now-view.moved_at,64u);
    view.moved_at=now;
    int edge=y<48?y-48:y>381?y-381:0;
    int speed=LV_CLAMP(-720,edge*(12+LV_ABS(edge)/3),720);
    view.carry+=dt*speed;
    int pos=LV_CLAMP(0,view.position+view.carry/1000,view.limit);
    view.carry%=1000;
    place(NULL,pos);
    int to=view.grid?LV_CLAMP(0,(y+pos)/GRID_PITCH*3+LV_CLAMP(0,(pt.x-20)/127,2),view.n-1)
                    :LV_CLAMP(0,(y+pos-view.top)/CARD_PITCH,view.n-1);
    move_held(to,true);
    lv_obj_set_pos(obj,view.grid?pt.x-20-view.offset_x:0,y+pos-view.offset_y);
}
