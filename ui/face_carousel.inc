// The header, navigation controls and apply button stay fixed. A viewport
// between the arrows holds at most two native-size previews.
enum { FACE_PITCH=224, FACE_LOOP=FACE_COUNT*FACE_PITCH, DOT_STEP=18 };
typedef struct {lv_obj_t *object;unsigned id;} face_card;
static struct {
    lv_obj_t *track,*pill[2],*apply,*name;
    face_card card[2];
    int pos,target,origin;
    bool dragging;
} carousel;

static int face_wrap(int pos){
    pos%=FACE_LOOP;
    return pos<0?pos+FACE_LOOP:pos;
}
static void face_place(face_card *card,unsigned id,int offset){
    // The card lifts as it approaches the centre. Horizontal tracking stays
    // one-to-one, including when the user catches a settling animation.
    int x=14+offset,y=6*offset*offset/(FACE_PITCH*FACE_PITCH);
    if(!card->object || card->id!=id){
        if(card->object)lv_obj_delete(card->object);
        card->id=id;
        card->object=preview(carousel.track,x,y,id);
    }else lv_obj_set_pos(card->object,x,y);
}
static void carousel_position(void *track,int32_t pos){
    (void)track;
    carousel.pos=pos;
    int wrapped=face_wrap(pos),t=wrapped%FACE_PITCH;
    unsigned left_id=wrapped/FACE_PITCH,right_id=(left_id+1)%FACE_COUNT;
    face_card *left=&carousel.card[0],*right=&carousel.card[1];
    if((right->object && right->id==left_id) || (left->object && left->id==right_id)){
        face_card tmp=*left;*left=*right;*right=tmp;
    }
    face_place(left,left_id,-t);
    if(t)face_place(right,right_id,FACE_PITCH-t);
    else if(right->object)lv_obj_set_x(right->object,236);

    // Keep each title intact while the previews cross. Only glyph ink fades.
    int focus=t<=FACE_PITCH/2?-t:FACE_PITCH-t;
    perf_label(carousel.name,faces[focus<=0?left_id:right_id].name);
    lv_obj_set_x(carousel.name,90+focus/6);
    perf_num(carousel.name,LV_STYLE_TEXT_OPA,255-1020*focus*focus/(FACE_PITCH*FACE_PITCH));

    // The leading end of the indicator arrives first. A second segment only
    // becomes visible at the seam between the last and first face.
    int stretch=16*t*(FACE_PITCH-t)/(FACE_PITCH*FACE_PITCH);
    int start=2+(wrapped*DOT_STEP+FACE_PITCH/2)/FACE_PITCH-stretch;
    lv_color_t accent=lv_color_mix(C(color_for(right_id,prefs.style[right_id])),
                                   C(color_for(left_id,prefs.style[left_id])),t*255/FACE_PITCH);
    for(int i=0;i<2;i++){
        lv_obj_t *pill=carousel.pill[i];
        lv_obj_set_x(pill,start-i*FACE_COUNT*DOT_STEP);
        lv_obj_set_width(pill,14+2*stretch);
        lv_obj_set_style_bg_color(pill,accent,0);
    }
}
static void carousel_done(lv_anim_t *a){
    (void)a;
    carousel.pos=carousel.target=face_wrap(carousel.target);
    if(carousel.card[1].object){
        lv_obj_delete(carousel.card[1].object);
        carousel.card[1].object=NULL;
    }
}
void picker_cancel(void){
    if(!carousel.track)return;
    lv_anim_delete(carousel.track,carousel_position);
    carousel.dragging=false;
    if(carousel.pos!=carousel.target)carousel_position(carousel.track,carousel.target);
    carousel_done(NULL);
}
static void carousel_snap(int target,int speed,bool button_press){
    // Commit the logical destination immediately. A fast Apply, Edit, or
    // second arrow tap addresses it even if the drawing is still settling.
    carousel.dragging=false;
    carousel.target=target;
    unsigned id=face_wrap(target)/FACE_PITCH;
    if(candidate!=id){
        candidate=id;load_draft();
        perf_label(carousel.apply,id==prefs.selected?"使用中":"应用");
        lv_obj_set_style_bg_color(lv_obj_get_parent(carousel.apply),C(color_for(id,draft_style)),0);
    }
    int delta=target-carousel.pos,distance=LV_ABS(delta);
    if(!distance){picker_cancel();return;}
    int ms=LV_MIN(270,130+distance/2);
    int tangent=button_press?delta:LV_CLAMP(-2*distance,speed*motion_duration(ms)/1000,2*distance);
    if((delta>0)!=(tangent>0))tangent=0;
    animate_from(carousel.track,carousel_position,carousel.pos,target,ms,tangent,carousel_done);
}
bool picker_drag(int dx,int speed,bool released){
    if(!carousel.track || aod)return false;
    if(!carousel.dragging){
        lv_anim_delete(carousel.track,carousel_position);
        carousel.dragging=true;
        carousel.origin=carousel.pos;
    }
    int base=carousel.origin+FACE_PITCH/2-face_wrap(carousel.origin+FACE_PITCH/2)%FACE_PITCH;
    int move=LV_CLAMP(-FACE_PITCH,carousel.origin-dx-base,FACE_PITCH);
    if(base+move!=carousel.pos)carousel_position(carousel.track,base+move);
    if(released){
        int projected=move-LV_CLAMP(-96,speed*110/1000,96);
        if(move>=16 && projected>=55)base+=FACE_PITCH;
        if(move<=-16 && projected<=-55)base-=FACE_PITCH;
        carousel_snap(base,-speed,false);
    }
    return true;
}
static void carousel_deleted(lv_event_t *e){
    if(lv_event_get_target_obj(e)==carousel.track)carousel.track=NULL;
}
static void carousel_create(void){
    carousel.track=box(root,87,86,236,258,0,0);
    lv_obj_set_style_bg_opa(carousel.track,LV_OPA_TRANSP,0);
    lv_obj_add_event_cb(carousel.track,carousel_deleted,LV_EVENT_DELETE,NULL);
    for(int i=0;i<2;i++){
        // Narrow, stationary feathering hides the rectangular cut at the
        // viewport edges without a mask or an intermediate layer.
        lv_obj_t *edge=box(root,i?309:87,90,14,254,0,0);
        lv_obj_set_style_bg_grad_dir(edge,LV_GRAD_DIR_HOR,0);
        lv_obj_set_style_bg_grad_color(edge,C(0),0);
        lv_obj_set_style_bg_main_opa(edge,i?0:255,0);
        lv_obj_set_style_bg_grad_opa(edge,i?255:0,0);
    }
    carousel.name=label(root,90,347,230,UI_BODY,WHITE,"");
    lv_obj_t *rail=box(root,(W-FACE_COUNT*DOT_STEP)/2,388,FACE_COUNT*DOT_STEP,6,0,0);
    for(int i=0;i<FACE_COUNT;i++)box(rail,6+i*DOT_STEP,0,6,6,3,0x40434a);
    for(int i=0;i<2;i++)carousel.pill[i]=box(rail,0,0,14,6,3,WHITE);
    carousel.target=candidate*FACE_PITCH;
    carousel_position(carousel.track,carousel.target);
}
