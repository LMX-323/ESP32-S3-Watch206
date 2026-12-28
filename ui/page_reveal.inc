// A rounded aperture follows the pressed tile. Keep text at native size
// and expose each line only when its ink fits inside the window.
enum { BADGE_END=190, BODY_IN=271, LINE_FADE=136, MAX_LINES=16 };
typedef struct {
    lv_obj_t *label;
    int start;
} reveal_line;
static struct {
    lv_obj_t *page,*backdrop;
    lv_area_t source,frame,visible;
    watch_page icon;
    int progress,radius;
    bool closing,pin_status,status_dirty;
    unsigned count;
    reveal_line line[MAX_LINES];
} reveal_page;

void transition_status_changed(void){
    if(reveal_page.page && reveal_page.pin_status)reveal_page.status_dirty=true;
}
static int reveal_opacity(int progress,int first,int last){
    return motion_sample(0,255,progress-first,last-first,0);
}
static void line_opacity(lv_event_t *e){
    const reveal_line *line=lv_event_get_user_data(e);
    int p=reveal_page.progress;
    if(p>=line->start+LINE_FADE)return;
    lv_layer_t *layer=lv_event_get_layer(e);
    int alpha=reveal_opacity(p,line->start,line->start+LINE_FADE);
    layer->opa=LV_OPA_MIX2(layer->opa,alpha);
}
static void forget_line(lv_event_t *e){
    reveal_line *line=lv_event_get_user_data(e);
    line->label=NULL;
}
static lv_area_t line_ink(lv_obj_t *label){
    lv_area_t a;lv_obj_get_coords(label,&a);
    lv_point_t size;
    lv_text_get_size(&size,lv_label_get_text(label),lv_obj_get_style_text_font(label,0),
                     lv_obj_get_style_text_letter_space(label,0),0,LV_COORD_MAX,LV_TEXT_FLAG_NONE);
    int space=lv_area_get_width(&a)-size.x;
    lv_text_align_t align=lv_obj_get_style_text_align(label,0);
    if(space>0 && align!=LV_TEXT_ALIGN_AUTO){
        // Allow for glyph overhang and rounding of centred text.
        int left=align==LV_TEXT_ALIGN_CENTER?space/2:align==LV_TEXT_ALIGN_RIGHT?space:0;
        a.x1+=LV_MAX(0,left-3);
        a.x2-=LV_MAX(0,space-left-3);
    }
    return a;
}
static void prepare_lines(lv_obj_t *page,lv_area_t s){
    unsigned n=lv_obj_get_child_count(page);
    for(unsigned i=0;i<n && reveal_page.count<MAX_LINES;i++){
        lv_obj_t *o=lv_obj_get_child(page,i);
        if(!lv_obj_check_type(o,&lv_label_class) || lv_obj_has_flag(o,LV_OBJ_FLAG_HIDDEN))continue;
        const char *text=lv_label_get_text(o);
        if(!text || !*text)continue;
        lv_area_t a=line_ink(o);
        // With an initial inset <= 12 px, all four edges and the inset
        // shrink in proportion to the remaining distance.
        int safe=LV_MIN(a.x1*1000/(s.x1+12),(W-1-a.x2)*1000/(W-1-s.x2+12));
        safe=LV_MIN(safe,a.y1*1000/(s.y1+12));
        safe=LV_MIN(safe,(H-1-a.y2)*1000/(H-1-s.y2+12));
        reveal_line *line=&reveal_page.line[reveal_page.count++];
        line->start=LV_CLAMP(BODY_IN,1000-safe,1000-LINE_FADE);
        line->label=o;
        lv_obj_add_event_cb(o,line_opacity,LV_EVENT_DRAW_MAIN_BEGIN,line);
        lv_obj_add_event_cb(o,forget_line,LV_EVENT_DELETE,line);
    }
}
static void page_clip(lv_event_t *e){
    const lv_area_t *v=&reveal_page.visible;
    int p=reveal_page.progress;
    if(lv_event_get_code(e)==LV_EVENT_COVER_CHECK){
        // A DMA strip crossing the boundary still needs its background.
        const lv_area_t *a=lv_event_get_cover_area(e);
        if((reveal_page.icon!=PAGE_COUNT && reveal_page.icon!=HOME && p<BODY_IN) ||
           a->x1<v->x1 || a->x2>v->x2 || a->y1<v->y1 || a->y2>v->y2)
            lv_event_set_cover_res(e,LV_COVER_RES_MASKED);
        return;
    }
    lv_layer_t *layer=lv_event_get_layer(e);
    lv_area_t *a=&layer->_clip_area;
    if(reveal_page.pin_status){
        if(a->y2<STATUS_HEIGHT){layer->opa=0;return;}
        a->y1=LV_MAX(a->y1,STATUS_HEIGHT);
    }
    if(reveal_page.radius && (p<BODY_IN || a->x1<v->x1 || a->x2>v->x2 || a->y1<v->y1 || a->y2>v->y2)){
        // Keep the corners outside the rectangular content clip. No
        // full-screen rounded mask, framebuffer copy or transformed layer.
        watch_page id=reveal_page.icon;
        lv_color_t accent=C(id==HOME?accent_color():registry[id].color);
        int badge=id==HOME?0:255-reveal_opacity(p,140,BODY_IN);
        lv_draw_rect_dsc_t rim;lv_draw_rect_dsc_init(&rim);
        rim.radius=reveal_page.radius;
        rim.bg_color=lv_color_mix(C(launcher_color(id)),C(0),badge);
        rim.border_width=1;rim.border_color=accent;
        rim.border_opa=LV_MIN(118,reveal_page.radius*4);
        lv_draw_rect(layer,&rim,&reveal_page.frame);
        if(badge){
            lv_color_t ink=lv_color_mix(accent,rim.bg_color,badge);
            // Lift only the small A8 symbol. Text and the app itself stay
            // at device resolution throughout the hand-off.
            int scale=LV_SCALE_NONE+(system_saver()?0:motion_sample(0,154,p,BODY_IN,120));
            draw_launch_glyph(layer,(v->x1+v->x2)/2,(v->y1+v->y2)/2,id,
                              lv_color_to_u32(ink)&0xffffff,scale);
        }
        if(id!=HOME && p<BADGE_END){
            layer->opa=0;
            return;
        }
        if(id!=HOME && p<BODY_IN)layer->opa=reveal_opacity(p,BADGE_END,BODY_IN);
    }
    a->x1=LV_MAX(a->x1,v->x1);a->x2=LV_MIN(a->x2,v->x2);
    a->y1=LV_MAX(a->y1,v->y1);a->y2=LV_MIN(a->y2,v->y2);
}
static void dirty_strip(int x1,int y1,int x2,int y2){
    if(x1>x2 || y1>y2)return;
    lv_area_t a={x1,y1,x2,y2};
    lv_obj_invalidate_area(root,&a);
}
// Only for pages already covered or dirtied explicitly by page_extent.
// Keep suppression scoped to the flag change, never to app callbacks.
static void page_hidden(lv_obj_t *page,bool hidden){
    lv_display_t *display=lv_obj_get_display(page);
    lv_display_enable_invalidation(display,false);
    lv_obj_set_flag(page,LV_OBJ_FLAG_HIDDEN,hidden);
    lv_display_enable_invalidation(display,true);
}
static void page_extent(void *unused,int32_t progress){
    (void)unused;
    int before=reveal_page.progress;
    reveal_page.progress=progress;
    bool badge=reveal_page.icon!=PAGE_COUNT;
    int t=1000-progress;
    lv_area_t s=reveal_page.source;
    lv_area_t next={s.x1*t/1000,s.y1*t/1000,
                    W-1-(W-1-s.x2)*t/1000,H-1-(H-1-s.y2)*t/1000};
    lv_area_t old=reveal_page.visible,frame=reveal_page.frame;
    int radius=LV_MIN(37,LV_MIN(lv_area_get_width(&s),lv_area_get_height(&s))/2);
    reveal_page.radius=badge?(radius*t+500)/1000:0;
    int pad=(reveal_page.radius*3+9)/10;
    reveal_page.frame=next;
    reveal_page.visible=(lv_area_t){next.x1+pad,next.y1+pad,next.x2-pad,next.y2-pad};
    if(reveal_page.pin_status)reveal_page.visible.y1=LV_MAX(reveal_page.visible.y1,STATUS_HEIGHT);
    lv_area_t inner=reveal_page.closing?reveal_page.visible:old;
    lv_area_t outer=reveal_page.closing?frame:next;
    if(reveal_page.pin_status)outer.y1=LV_MAX(outer.y1,STATUS_HEIGHT);
    if(!before || (badge && reveal_page.icon!=HOME && LV_MIN(before,progress)<BODY_IN)){
        lv_obj_invalidate_area(root,&outer);
        return;
    }
    dirty_strip(outer.x1,outer.y1,outer.x2,inner.y1-1);
    dirty_strip(outer.x1,inner.y2+1,outer.x2,outer.y2);
    dirty_strip(outer.x1,inner.y1,inner.x1-1,inner.y2);
    dirty_strip(inner.x2+1,inner.y1,outer.x2,inner.y2);
    for(unsigned i=0;i<reveal_page.count;i++){
        const reveal_line *line=&reveal_page.line[i];
        if(!line->label || LV_MAX(before,progress)<=line->start ||
           LV_MIN(before,progress)>=line->start+LINE_FADE)continue;
        if(reveal_opacity(before,line->start,line->start+LINE_FADE)==
           reveal_opacity(progress,line->start,line->start+LINE_FADE))continue;
        // Time and sensor updates can change the string mid-transition.
        // The newly exposed strips already cover everything outside inner.
        lv_area_t a=line_ink(line->label);
        dirty_strip(LV_MAX(a.x1,inner.x1),LV_MAX(a.y1,inner.y1),
                    LV_MIN(a.x2,inner.x2),LV_MIN(a.y2,inner.y2));
    }
}
static void page_end(lv_anim_t *a){
    if(!reveal_page.page)return;
    if(!a)lv_anim_delete(&reveal_page,page_extent);
    release_launch_glyph();
    lv_obj_t *page=reveal_page.page;
    reveal_page.page=NULL;
    lv_obj_remove_event_cb(page,page_clip);
    if(reveal_page.status_dirty)dirty_strip(0,0,W-1,STATUS_HEIGHT-1);
    for(unsigned i=0;i<reveal_page.count;i++){
        lv_obj_t *o=reveal_page.line[i].label;
        if(!o)continue;
        lv_obj_remove_event_cb(o,line_opacity);
        lv_obj_remove_event_cb(o,forget_line);
    }
    reveal_page.count=0;
    if(reveal_page.backdrop){
        if(a)page_hidden(reveal_page.backdrop,true);
        lv_obj_delete(reveal_page.backdrop);
        reveal_page.backdrop=NULL;
    }
    if(reveal_page.closing){
        if(a){
            lv_obj_invalidate_area(root,&reveal_page.source);
            page_hidden(page,true);
        }
        lv_obj_delete(page);
    }else if(under){
        if(a)page_hidden(under,true);
        else lv_obj_add_flag(under,LV_OBJ_FLAG_HIDDEN);
    }
}
static void page_begin(lv_obj_t *page,lv_area_t source,watch_page icon,bool closing,int start,bool shared_bar){
    reveal_page.page=page;
    reveal_page.source=source;
    reveal_page.icon=icon;
    reveal_page.frame=reveal_page.visible=closing?(lv_area_t){0,0,W-1,H-1}:source;
    reveal_page.progress=start;
    reveal_page.closing=closing;
    // The two identical status bars form one stationary header. Keep the
    // expanding rim off the clock and transfer the bar only on live updates.
    reveal_page.pin_status=shared_bar && icon!=PAGE_COUNT && source.y1>=STATUS_HEIGHT;
    reveal_page.status_dirty=false;
    lv_obj_add_event_cb(page,page_clip,LV_EVENT_COVER_CHECK,NULL);
    lv_obj_add_event_cb(page,page_clip,LV_EVENT_DRAW_MAIN_BEGIN,NULL);
    if(icon!=PAGE_COUNT && icon!=HOME)prepare_lines(page,source);
    int ms=LV_MIN((int)watch_transition_ms,closing?205:265);
    if(closing)ms=ms*(400+start*6/10)/1000;
    animate_from(&reveal_page,page_extent,start,closing?0:1000,
                 ms,closing?-start*4/5:900,page_end);
}
