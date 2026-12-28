static lv_obj_t *terminal_panel(lv_obj_t *parent,bool mini,unsigned ink){
    int w=mini?176:370;
    int h=mini?146:270;
    int header=mini?38:56;
    lv_obj_t *panel=box(parent,mini?14:20,mini?25:39,w,h,mini?12:20,0x071618);
    lv_obj_set_style_border_width(panel,1,0);
    lv_obj_set_style_border_color(panel,C(0x346060),0);
    box(panel,0,header,w-2,1,0,0x346060);
    left(panel,mini?11:23,mini?7:13,w-55,mini?&watch_17:&watch_22,ink,">_  watch206");
    for(int i=0;i<3;i++){
        int d=mini?5:8;
        box(panel,w-(mini?35:65)+i*(mini?8:14),(header-d)/2,d,d,d/2,i==2?ink:0x407674);
    }
    return panel;
}
static void terminal(void){
    unsigned ink=face_color();
    lv_obj_t *panel=terminal_panel(root,false,ink);
    clocktext=label(panel,0,80,368,&dial_102,ink,"");
    box(panel,23,227,54,1,0,0x407674);
    date=label(panel,80,211,208,&watch_22,WHITE,"");
    box(panel,291,227,54,1,0,0x407674);
}
static void terminal_preview(lv_obj_t *p){
    unsigned ink=color_for(candidate,draft_style);
    lv_obj_t *panel=terminal_panel(p,true,ink);
    label(panel,0,50,174,&dial_48,ink,"10:28");
    label(panel,0,109,174,&watch_17,WHITE,"12 / 24");
}
