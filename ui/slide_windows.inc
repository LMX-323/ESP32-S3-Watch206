// Trim monochrome bands and other vertically repeated pixels out of QSPI
// transfers. For every column, *all* intervening row pairs must match.
// A cache miss, the moving seam and a live launcher always keep their damage.
#ifdef SLIDE_CACHE
static uint32_t still_columns(int first,int last,int old_y,int new_y){
    slide_plane *p=raster.home;
    int lo=first-LV_MAX(old_y,new_y),hi=last-LV_MIN(old_y,new_y);
    if(lo<0 || hi>=H){
        if(slide.page!=CONTROL)return 0;
        p=raster.sheet;
        lo+=slide.sign*H;hi+=slide.sign*H;
    }
    if(!p || lo<0 || hi>=H)return 0;
    uint32_t bits=(1u<<STRIP_COLS)-1;
    for(int i=lo+1;i<=hi && bits;i++)bits&=p->same[i];
    return bits;
}

// Conservative penalties in equivalent pixels, not timings. Keep small
// savings from multiplying window commands and partial-buffer handoffs.
enum { BAND=12, MAX_BANDS=(H+BAND-1)/BAND, WINDOW_PX=1000, STRIP_PX=5600 };
typedef struct { int16_t l,r; } span;
typedef struct { span side[2],use[2];int cost,previous; } strip_plan;
static int span_cost(span x,int h,int capacity){
    if(x.l>x.r)return 0;
    int w=x.r-x.l+1,rows=(capacity/w)&~1;
    return w*h+WINDOW_PX+STRIP_PX*(1+(h-1)/LV_MAX(2,rows));
}
static span span_union(span a,span b){
    return (span){LV_MIN(a.l,b.l),LV_MAX(a.r,b.r)};
}
static span band_span(lv_area_t a,uint32_t same,int first,int last){
    while(first<=last && (same&(1u<<first)))first++;
    while(last>=first && (same&(1u<<last)))last--;
    return (span){LV_MAX(a.x1,strip_x(first)),LV_MIN(a.x2,strip_x(last+1)-1)};
}
// Choose one window or two tighter windows per band group, charging the
// actual number of DMA strips. At most 42 bands fit on the watch.
static bool plan_window(slide_damage *out,lv_area_t a,int old_y,int new_y,int capacity){
    if(lv_area_get_size(&a)<3200 ||
       (slide.page==LAUNCHER && a.y1>=H+LV_MAX(old_y,new_y))){
        if(out->count>=DAMAGE_LIMIT)return false;
        out->area[out->count++]=a;
        return true;
    }
    int n=(lv_area_get_height(&a)+BAND-1)/BAND;
    strip_plan b[MAX_BANDS+1];
    b[0].cost=0;
    int left=0,right=STRIP_COLS-1;
    while(strip_x(left+1)<=a.x1)left++;
    while(strip_x(right)>a.x2)right--;
    for(int i=1;i<=n;i++){
        int top=a.y1+(i-1)*BAND,bottom=LV_MIN(a.y2,top+BAND-1);
        uint32_t same=still_columns(top,bottom,old_y,new_y);
        span blank={W,-1};
        b[i].side[0]=band_span(a,same,left,LV_MIN(10,right));
        b[i].side[1]=band_span(a,same,LV_MAX(left,11),right);
        for(int k=0;k<2;k++)if(b[i].side[k].l>b[i].side[k].r)b[i].side[k]=blank;
        b[i].cost=INT32_MAX;
        span l=blank,r=blank;
        for(int j=i;j>0;j--){
            l=span_union(l,b[j].side[0]);r=span_union(r,b[j].side[1]);
            span both=span_union(l,r);
            int h=bottom-(a.y1+(j-1)*BAND)+1;
            int one=span_cost(both,h,capacity),two=one;
            if(l.r>=0 && r.l<W && (r.l-l.r-1)*h>WINDOW_PX)
                two=span_cost(l,h,capacity)+span_cost(r,h,capacity);
            int cost=b[j-1].cost+LV_MIN(one,two);
            if(cost<=b[i].cost){
                b[i].cost=cost;b[i].previous=j-1;
                b[i].use[0]=two<one?l:both;
                b[i].use[1]=two<one?r:blank;
            }
        }
    }
    for(int i=n;i>0;i=b[i].previous)for(int k=0;k<2;k++){
        span x=b[i].use[k];
        if(x.l>x.r)continue;
        if(out->count>=DAMAGE_LIMIT)return false;
        out->area[out->count++]=(lv_area_t){x.l,a.y1+b[i].previous*BAND,
                                           x.r,LV_MIN(a.y2,a.y1+i*BAND-1)};
    }
    return true;
}
// Small disconnected rectangles from different widgets can share a single
// DMA handoff when the gap costs less than a second transfer.
static void pack_windows(slide_damage *d,unsigned capacity){
    for(unsigned i=0;i<d->count;i++){
        lv_area_t *a=&d->area[i];
        if(lv_area_get_size(a)>=capacity)continue;
        for(unsigned j=i+1;j<d->count;){
            lv_area_t u,*b=&d->area[j];
            lv_area_join(&u,a,b);
            if(lv_area_get_size(&u)<=capacity &&
               lv_area_get_size(&u)<=lv_area_get_size(a)+lv_area_get_size(b)+STRIP_PX){
                *a=u;*b=d->area[--d->count];
            }else j++;
        }
    }
}
static void raster_windows(slide_damage *damage,int old_y,int new_y){
    if(!raster.moving)return;
    slide_damage out={0};
    int capacity=(int)lv_display_get_buf_active(lv_display_get_default())->data_size/2;
    bool ok=true;
    for(unsigned i=0;i<damage->count && ok;i++)
        ok=plan_window(&out,damage->area[i],old_y,new_y,capacity);
    if(ok){
        pack_windows(&out,capacity);
        *damage=out;
    }
    plane_clip(raster.home,old_y,new_y);
    if(slide.page==CONTROL)plane_clip(raster.sheet,old_y-slide.sign*H,new_y-slide.sign*H);
}
#endif
