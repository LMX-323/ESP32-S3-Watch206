// Windows-only instrumentation. F1 toggles the HUD. No LVGL objects or timers.
#pragma once
static void sample_clock(void);
static struct {
    bool on,safe,trace,preview,held,tracking;
    int seconds,dpi;
    POINT path[64];
    unsigned n,partial,area,frames;
    LARGE_INTEGER start,freq;
    double ms;
} dbg={.dpi=96};

static void dbg_frame(lv_event_t *e){
    (void)e;
    if(!dbg.on)return;
    dbg.partial=0;
    QueryPerformanceCounter(&dbg.start);
}
static void dbg_flush(unsigned area,bool last){
    if(!dbg.on)return;
    if(watch_asleep()){
        dbg.n=0;dbg.tracking=false;
        return;
    }
    dbg.partial+=area;
    if(last){
        LARGE_INTEGER end;
        QueryPerformanceCounter(&end);
        dbg.ms=(end.QuadPart-dbg.start.QuadPart)*1000.0/dbg.freq.QuadPart;
        dbg.area=dbg.partial;
        dbg.frames++;
    }
}
static void dbg_clock(watch_data *d){
    if(!dbg.held)return;
    d->hour=dbg.seconds/3600;
    d->minute=dbg.seconds/60%60;
    d->second=dbg.seconds%60;
}
static void dbg_touch(int x,int y,bool pressed){
    if(!dbg.trace||dbg.preview||watch_asleep()||(!pressed&&!dbg.tracking))return;
    if(!dbg.tracking)dbg.n=0;
    dbg.tracking=pressed;
    if(dbg.n==64){
        memmove(dbg.path,dbg.path+1,63*sizeof(POINT));
        dbg.n--;
    }
    dbg.path[dbg.n++]=(POINT){x,y};
    if(window)InvalidateRect(window,NULL,FALSE);
}
static bool dbg_key(WPARAM key,watch_data *d){
    if(key==VK_OEM_MINUS)key=VK_F11;
    if(key==VK_OEM_PLUS)key=VK_F12;
    if(key<VK_F1||key>VK_F12||(!dbg.on&&key!=VK_F1))return false;
    if(watch_asleep())return true;
    bool changed=false;
    switch(key){
    case VK_F1:
        dbg.on=!dbg.on;
        dbg.safe=dbg.trace=dbg.preview=dbg.tracking=false;
        dbg.frames=dbg.area=dbg.n=0;dbg.ms=0;
        QueryPerformanceFrequency(&dbg.freq);
        if(dbg.held){dbg.held=false;sample_clock();changed=true;}
        break;
    case VK_F2:dbg.safe=!dbg.safe;break;
    case VK_F3:dbg.trace=!dbg.trace;dbg.n=0;dbg.tracking=false;break;
    case VK_F4:case VK_F5:case VK_F6:
        if(key==VK_F4&&dbg.held){
            dbg.held=false;sample_clock();
        }else{
            if(!dbg.held)dbg.seconds=(d->hour*60+d->minute)*60+d->second;
            dbg.held=true;
            int step=key==VK_F4?0:key==VK_F5?-60:60;
            dbg.seconds=(dbg.seconds+86400+step)%86400;
            dbg_clock(d);
        }
        changed=true;break;
    case VK_F7:d->battery=d->battery>=5?d->battery-5:0;changed=true;break;
    case VK_F8:d->battery=d->battery<=95?d->battery+5:100;changed=true;break;
    case VK_F9:system_demo_notice();break;
    case VK_F10:if(!down)dbg.preview=!dbg.preview;break;
    case VK_F11:if(dbg.dpi>50)dbg.dpi--;break;
    case VK_F12:if(dbg.dpi<200)dbg.dpi++;break;
    }
    if(changed)watch_update(d);
    if(window)InvalidateRect(window,NULL,FALSE);
    return true;
}
static void dbg_text(HDC dc,int x,int y,const char *s){
    TextOutA(dc,x,y,s,(int)strlen(s));
}
static void dbg_paint(HDC dc){
    if(!dbg.on||watch_asleep())return;
    int saved=SaveDC(dc);
    if(!saved)return;
    SelectObject(dc,GetStockObject(ANSI_FIXED_FONT));
    SelectObject(dc,GetStockObject(DC_PEN));
    SelectObject(dc,GetStockObject(NULL_BRUSH));
    SetDCPenColor(dc,RGB(80,255,220));
    SetTextColor(dc,RGB(180,255,235));
    SetBkColor(dc,RGB(0,0,0));
    char line[96];
    if(dbg.preview){
        // Diagonal sqrt(410^2+502^2) = 648.15 px. Calibrate the 25.4 mm rule.
        int w=(int)(WIDTH*2.06*dbg.dpi/648.15+0.5);
        int h=(int)(HEIGHT*2.06*dbg.dpi/648.15+0.5);
        int left=(WIDTH-dbg.dpi)/2;
        BITMAPINFO bi={0};
        bi.bmiHeader=(BITMAPINFOHEADER){.biSize=sizeof(BITMAPINFOHEADER),
            .biWidth=WIDTH,.biHeight=-HEIGHT,.biPlanes=1,.biBitCount=32};
        PatBlt(dc,0,0,WIDTH,HEIGHT,BLACKNESS);
        SetStretchBltMode(dc,HALFTONE);
        SetBrushOrgEx(dc,0,0,NULL);
        StretchDIBits(dc,(WIDTH-w)/2,92+(320-h)/2,w,h,0,0,WIDTH,HEIGHT,
                      pixels,&bi,DIB_RGB_COLORS,SRCCOPY);
        snprintf(line,sizeof line,"2.06 in   %d DPI   -/+   F10 exit",dbg.dpi);
        dbg_text(dc,32,35,line);
        MoveToEx(dc,left,433,NULL);LineTo(dc,left,449);
        MoveToEx(dc,left,441,NULL);LineTo(dc,left+dbg.dpi,441);
        MoveToEx(dc,left+dbg.dpi,433,NULL);LineTo(dc,left+dbg.dpi,449);
        dbg_text(dc,88,459,"Set line to 25.4 mm");
    }else{
        lv_mem_monitor_t mem;
        lv_mem_monitor(&mem);
        snprintf(line,sizeof line,"#%u %.2fms %upx free %zuKiB frag %u%%",
                 dbg.frames,dbg.ms,dbg.area,mem.free_size/1024,(unsigned)mem.frag_pct);
        dbg_text(dc,24,38,line);
        snprintf(line,sizeof line,"%02d:%02d:%02d %s %u%%   F2 R48? %s   F3 %s",
                 model.hour,model.minute,model.second,dbg.held?"hold":"live",
                 model.battery,dbg.safe?"on":"off",dbg.trace?"on":"off");
        dbg_text(dc,24,56,line);
        if(dbg.safe)RoundRect(dc,1,1,WIDTH-1,HEIGHT-1,96,96);
        if(dbg.trace&&dbg.n){
            POINT p=dbg.path[dbg.n-1];
            SetDCPenColor(dc,RGB(255,110,70));
            if(dbg.n>1)Polyline(dc,dbg.path,(int)dbg.n);
            Ellipse(dc,p.x-6,p.y-6,p.x+7,p.y+7);
        }
    }
    RestoreDC(dc,saved);
}
