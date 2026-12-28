#include "internal.h"

// Normalised contours and deterministic fine detail. No framebuffer cache.
static const int ridge[][22]={
 {205,202,214,231,225,210,229,241,237,247,253,242,244,231,221,212,222,202,191,201,212,203},
 {236,248,258,249,253,270,272,280,273,266,273,266,259,244,249,252,240,238,223,217,234,230},
 {250,266,269,284,283,298,297,303,304,309,297,288,285,278,284,267,271,254,248,265,259,245},
 {272,285,295,310,317,323,326,338,346,334,333,323,316,314,309,307,300,286,292,273,286,281},
 {309,314,329,333,349,352,360,354,360,363,370,365,350,341,345,330,336,323,311,319,301,304}
};
static const unsigned rock[]={0x9e607f,0x664873,0x433764,0x232747,0x0c1325};
static void fill(lv_layer_t *l,int x,int y,int w,int h,unsigned rgb,int r,int opa){
    if(w<=0||h<=0)return;
    lv_area_t a={x,y,x+w-1,y+h-1};
    if(a.y2<l->_clip_area.y1||a.y1>l->_clip_area.y2||a.x1>l->_clip_area.x2||a.x2<l->_clip_area.x1)return;
    lv_draw_rect_dsc_t d;lv_draw_rect_dsc_init(&d);
    d.bg_color=C(rgb);d.bg_opa=opa;d.radius=r;
    lv_draw_rect(l,&d,&a);
}
static unsigned blend(unsigned a,unsigned b,int t,int n){
    unsigned c=0;
    for(int i=0;i<24;i+=8)c|=((((a>>i)&255)*(n-t)+((b>>i)&255)*t)/n)<<i;
    return c;
}
static void paint(lv_event_t *e){
    lv_layer_t *l=lv_event_get_layer(e);
    lv_area_t a;lv_obj_get_coords(lv_event_get_target_obj(e),&a);
    int w=lv_area_get_width(&a),h=lv_area_get_height(&a);
    #define X(i) (a.x1+(i)*w/410)
    #define Y(i) (a.y1+(i)*h/380)
    for(int y=LV_MAX(a.y1,l->_clip_area.y1);y<=LV_MIN(a.y2,l->_clip_area.y2);y++){
        int k=(y-a.y1)*380/h;
        unsigned c=k<115?blend(0x0a1230,0x51427b,k,115):
                   k<196?blend(0x51427b,0xfa897a,k-115,81):
                   k<254?blend(0xfa897a,0xffd598,k-196,58):0xffd598;
        fill(l,a.x1,y,w,1,c,0,255);
    }
    for(int i=0;i<48;i++){
        int x=(i*73+11)%410,y=16+(i*i*23+i*7)%138;
        int d=i%8==0?2:1;
        fill(l,X(x),Y(y),d,d,WHITE,1,85+i*3);
    }
    for(int i=7;i>=0;--i){
        int r=32+5*i;
        fill(l,X(220-r),Y(222-r),2*r*w/410,2*r*h/380,0xffedae,LV_RADIUS_CIRCLE,i?12:255);
    }
    for(int x=LV_MAX(l->_clip_area.x1,a.x1);x<=LV_MIN(l->_clip_area.x2,a.x2);++x){
        int u=(x-a.x1)*410/w,j=u/20,rem=u%20;
        int edge[6];edge[5]=a.y2+1;
        for(int k=0;k<5;k++){
            int dy=(ridge[k][j]*(20-rem)+ridge[k][j+1]*rem)/20;
            dy+=((u*311+k*97)^(u*7))%4;
            if(k==4||k==3){
                int pitch=9+k;
                dy-=LV_MAX(0,10-4*LV_ABS((u+k*8)%pitch-6))*(1+j%3)/2;
            }
            edge[k]=Y(dy);
        }
        for(int k=0;k<5;k++)fill(l,x,edge[k],1,edge[k+1]-edge[k],rock[k],0,255);
    }
    #undef X
    #undef Y
}
void landscape(lv_obj_t *p,int x,int y,int width,int height){
    lv_obj_t *o=box(p,x,y,width,height,0,0);
    lv_obj_add_event_cb(o,paint,LV_EVENT_DRAW_MAIN,NULL);
}
