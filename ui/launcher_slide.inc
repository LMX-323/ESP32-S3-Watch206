// HOME and its four neighbours share one signed axis. Only visible portions
// of the two pages are drawn. The original page owns services until
// the gesture lands, even when the user catches and reverses the animation.
#include "slide_windows.inc"
static void slide_position(void *unused,int32_t value){
    (void)unused;
    int next=LV_CLAMP(0,value,slide.extent);
    if(next==slide.position)return;
    slide_damage dirty={0};
#ifdef SLIDE_CACHE
    int old_y=slide.sign*slide.position;
#endif
    slide.near_only=LV_MIN(next,slide.position)>=slide.extent-CARD_LEAD;
    damage_pages(&dirty);
    slide.position=next;
    int a=slide.sign*slide.position,b=a-slide.sign*slide.extent;
    lv_display_t *display=lv_obj_get_display(slide.home);
    lv_display_enable_invalidation(display,false);
    slide_place(slide.home,a);
    slide_place(slide.panel,b);
    if(slide.page==CARDS)deck_follow(b);
    if(slide.page==LAUNCHER)deck_entrance(next*1000/slide.extent);
    lv_display_enable_invalidation(display,true);
    damage_pages(&dirty);
#ifdef SLIDE_CACHE
    raster_windows(&dirty,old_y,a);
    raster.own_damage=true;
#endif
    refresh_damage(&dirty);
#ifdef SLIDE_CACHE
    raster.own_damage=false;
#endif
}
static void slide_begin(watch_page page,int sign){
    slide.page=page;slide.sign=sign;
    slide.extent=drag.horizontal?W:H;
    if(current!=HOME)prepare_home();
    lv_display_t *display=lv_obj_get_display(root);
    lv_display_enable_invalidation(display,false);
    if(current==HOME){
        slide.home=root;
        slide.panel=new_page();
        slide.origin=slide.position=0;
        slide_place(slide.panel,-sign*slide.extent);
    }else{
        slide.home=under;
        slide.panel=root;
        slide.origin=slide.position=slide.extent;
        slide_place(slide.home,sign*slide.extent);
        lv_obj_remove_flag(slide.home,LV_OBJ_FLAG_HIDDEN);
    }
    // Side by side, both pages share the screen's opaque black fill. With
    // horizontal travel each DMA strip would otherwise paint it twice.
    if(drag.horizontal){
        lv_obj_set_style_bg_opa(slide.home,LV_OPA_TRANSP,0);
        lv_obj_set_style_bg_opa(slide.panel,LV_OPA_TRANSP,0);
    }
    // The original press remains locked. New contacts anywhere, including
    // over an icon on the arriving page, take over without clicking through.
    slide.shield=new_page();
    lv_obj_set_style_bg_opa(slide.shield,LV_OPA_TRANSP,0);
    lv_obj_add_flag(slide.shield,LV_OBJ_FLAG_HIDDEN|LV_OBJ_FLAG_CLICKABLE|LV_OBJ_FLAG_PRESS_LOCK);
    lv_display_enable_invalidation(display,true);
    if(current==HOME)shell_prepare(page,slide.panel);
    lv_obj_update_layout(slide.panel);
    if(page==CARDS)deck_lead(drag.anchor.y);
    // Resolving the initial width and height of an invisible input surface
    // must not trigger an otherwise unnecessary full-screen transfer.
    page_hidden(slide.shield,false);
    raster_begin();
}
static void slide_take_over(lv_point_t pt){
    lv_anim_delete(&slide,slide_position);
    slide.origin=slide.position;
    drag.anchor=pt;
    drag.tracking=drag.cancelled=true;
    drag.blocked=drag.scrolling=drag.edge=false;
    sample_start(pt);
}
static void slide_detach(bool commit){
    raster_end(commit);
    lv_obj_t *shield=slide.shield;
    lv_display_t *display=lv_obj_get_display(shield);
    lv_display_enable_invalidation(display,false);
    lv_obj_add_flag(shield,LV_OBJ_FLAG_HIDDEN);
    if(slide.page==CARDS)deck_follow(0);
    if(drag.horizontal){
        lv_obj_set_style_bg_opa(slide.home,LV_OPA_COVER,0);
        lv_obj_set_style_bg_opa(slide.panel,LV_OPA_COVER,0);
    }
    lv_display_enable_invalidation(display,true);
    slide.shield=slide.panel=slide.home=NULL;
    drag.tracking=false;
    drag.cancelled=true;
    lv_obj_delete(shield);
}
static void cancel_slide(void){
    if(!slide.shield)return;
    lv_anim_delete(&slide,slide_position);
    lv_obj_t *panel=slide.panel;
    if(slide.page==LAUNCHER && current==LAUNCHER)deck_entrance(1000);
    slide_detach(false);
    if(current==HOME){
        shell_discard();
        lv_obj_delete(panel);
    }else{
        lv_obj_add_flag(under,LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_pos(under,0,0);
    }
    lv_obj_set_pos(root,0,0);
}
static void slide_done(lv_anim_t *a){
    bool open=a->end_value!=0;
    if(open==(current!=HOME)){
        cancel_slide();
        return;
    }
    lv_obj_t *panel=slide.panel;
#ifdef SLIDE_CACHE
    bool composed=raster.moving;
#endif
    slide_detach(true);
    if(open)mount_page(slide.page,panel,false);
    else if(!resume_home()){returning=true;watch_show(HOME);}
#ifdef SLIDE_CACHE
    raster.landing=composed && current==(open?slide.page:HOME);
#endif
}
static void slide_settle(bool open){
    drag.tracking=false;
    glide(&slide,slide_position,slide.position,open?slide.extent:0,
          slide.sign*drag.speed,slide_done);
}
static void slide_lost(void){
    drag.speed=0;
    slide_settle(current!=HOME);
}
static void slide_drag(int travel,bool released){
    slide_position(NULL,slide.origin+slide.sign*travel);
    if(!released)return;
    int speed=slide.sign*drag.speed;
    // Keep the launcher's deliberate long pull and short flick. Other
    // panels retain their familiar 55/80 px opening and closing thresholds.
    bool open;
    if(slide.page==LAUNCHER){
        int projected=slide.position+speed*140/1000;
        open=projected>=(current==HOME?H*2/5:H*3/5);
    }else{
        open=slide.position>=(current==HOME?55:slide.extent-HOME_TRAVEL+1);
    }
    if(speed>=850)open=slide.position>=36;
    if(speed<=-850)open=slide.extent-slide.position<36;
    slide_settle(open);
}
