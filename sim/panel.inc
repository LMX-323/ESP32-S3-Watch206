// Win32 only. These controls never enter the LVGL tree or its dirty rectangles.
enum { PANEL=334, PAD=22, INNER=PANEL-2*PAD, PROFILE_Y=62, ACTION_Y=395 };
static const COLORREF paper=RGB(19,22,28), surface=RGB(36,41,50),
    white=RGB(241,245,250), soft=RGB(160,172,189), mint=RGB(102,228,187),
    amber=RGB(255,181,98), line_color=RGB(53,60,72);
static HFONT normal_font,small_font,medium_font,big_font;
static wchar_t status_text[80];
static void panel_fonts(void){
    normal_font=CreateFontW(-15,0,0,0,400,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Microsoft YaHei UI");
    small_font=CreateFontW(-13,0,0,0,400,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Microsoft YaHei UI");
    medium_font=CreateFontW(-17,0,0,0,600,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Microsoft YaHei UI");
    big_font=CreateFontW(-33,0,0,0,600,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
}
static void panel_free(void){
    DeleteObject(normal_font);DeleteObject(small_font);DeleteObject(medium_font);DeleteObject(big_font);
}
static void block(HDC dc,int x,int y,int w,int h,int r,COLORREF color){
    SetDCBrushColor(dc,color);
    if(r)RoundRect(dc,x,y,x+w+1,y+h+1,r,r);
    else Rectangle(dc,x,y,x+w+1,y+h+1);
}
static void caption(HDC dc,HFONT font,int x,int y,int w,int h,UINT align,COLORREF color,const wchar_t *s){
    RECT rect={x,y,x+w,y+h};
    SelectObject(dc,font);SetTextColor(dc,color);
    DrawTextW(dc,s,-1,&rect,align|DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX);
}
static void metric(HDC dc,int x,int w,const wchar_t *title,const wchar_t *value,COLORREF c){
    caption(dc,small_font,x,114,w,20,DT_LEFT,soft,title);
    caption(dc,big_font,x-1,133,w,41,DT_LEFT,c,value);
}
static void panel_content(HDC dc){
    SelectObject(dc,GetStockObject(NULL_PEN));
    SelectObject(dc,GetStockObject(DC_BRUSH));
    SetBkMode(dc,TRANSPARENT);
    block(dc,0,0,PANEL,HEIGHT,0,paper);
    caption(dc,medium_font,PAD,17,180,28,DT_LEFT,white,L"动画性能");
    bool fitted=perf.fitted && perf.mhz==40;
    caption(dc,small_font,PAD,17,INNER,28,DT_RIGHT,!perf.mhz||fitted?mint:amber,
        !perf.mhz?L"电脑实测":fitted?L"实机拟合 · 估算":
        perf.task_ns||perf.large_px_ns?L"S3 绘制校准 · 估算":L"未校准 · 估算");
    const wchar_t *profiles[]={L"40 MHz",L"80 MHz",L"PC 原速"};
    unsigned which=perf.mhz==40?0:perf.mhz==80?1:2;
    for(unsigned j=0;j<3;j++){
        int x=PAD+99*j;
        block(dc,x,PROFILE_Y,92,36,12,j==which?mint:surface);
        caption(dc,normal_font,x,PROFILE_Y,92,36,DT_CENTER,j==which?paper:white,profiles[j]);
    }
    wchar_t buf[96];
    unsigned first=perf.count>WINDOW_FRAMES?perf.count-WINDOW_FRAMES:0;
    frame_stats s=statistics(first);
    if(s.n)swprintf(buf,96,L"%.1f",s.fps);else wcscpy(buf,L"—");
    metric(dc,PAD,104,L"平均 FPS",buf,mint);
    if(s.n)swprintf(buf,96,L"%.1f",s.p95/1000.0);
    metric(dc,PAD+110,99,L"P95  (ms)",buf,white);
    if(s.n)swprintf(buf,96,L"%u",s.slow);
    metric(dc,PAD+216,78,L"> 33 ms",buf,s.slow?amber:white);
    block(dc,PAD,189,INNER,1,0,line_color);
    caption(dc,small_font,PAD,200,INNER,18,DT_LEFT,soft,L"帧间隔  /  ms");
    swprintf(buf,96,L"最近 %u 个间隔",s.n);
    caption(dc,small_font,PAD,200,INNER,18,DT_RIGHT,soft,buf);
    for(int i=1;i<=2;i++){
        int y=307-27*i;
        block(dc,PAD,y,252,1,0,line_color);
        caption(dc,small_font,PAD,y-10,INNER,20,DT_RIGHT,soft,i==1?L"16.7":L"33.3");
    }
    int x=PAD+248;
    for(unsigned i=perf.count;i>first && x>=PAD;i--){
        unsigned dt=perf.log[(i-1)%FRAME_CAP].interval;
        if(!dt)continue;
        int h=(int)LV_CLAMP(1,dt/617,77);
        block(dc,x,307-h,4,h,0,dt>SLOW_US?amber:mint);
        x-=6;
    }
    if(!s.n)caption(dc,small_font,PAD,246,250,40,DT_CENTER,white,L"滑动左侧表盘或点击回放");
    frame_sample f=perf.count?perf.log[(perf.count-1)%FRAME_CAP]:(frame_sample){0};
    swprintf(buf,96,L"绘制  %.2f ms",f.draw_us/1000.0);
    caption(dc,normal_font,PAD,317,146,24,DT_LEFT,white,buf);
    if(perf.mhz)swprintf(buf,96,L"QSPI  %.2f ms",f.bus_us/1000.0);else wcscpy(buf,L"QSPI  —");
    caption(dc,normal_font,PAD,317,INNER,24,DT_RIGHT,white,buf);
    swprintf(buf,96,L"刷新  %.1f%%     /     %u 块     /     %u 个绘制任务",
        100.0*f.pixels/(WIDTH*HEIGHT),f.chunks,f.tasks);
    caption(dc,small_font,PAD,347,INNER,22,DT_LEFT,soft,buf);
    block(dc,PAD,379,INNER,1,0,line_color);
    const wchar_t *buttons[]={run.active?L"停止回放":L"滑动回放",L"导出 CSV",L"清零"};
    for(int j=0;j<3;j++){
        int bx=PAD+j*109,bw=j==2?72:101;
        block(dc,bx,ACTION_Y,bw,37,12,j==0?RGB(35,69,64):surface);
        caption(dc,normal_font,bx,ACTION_Y,bw,37,DT_CENTER,
            j==0?mint:run.active?soft:white,buttons[j]);
    }
    const wchar_t *note=status_text;
    if(run.active){
        swprintf(buf,96,L"正在回放  %u / %u",run.index+1,run.limit);note=buf;
    }else if(!*note && run.failed)note=L"回放中断，请检查页面或提醒";
    else if(!*note && run.limit && run.index==run.limit)note=L"回放完成，可导出逐帧数据";
    if(!*note)note=L"鼠标拖动 · Esc 返回 · 空格息屏 / 唤醒";
    caption(dc,small_font,PAD,445,INNER,21,DT_LEFT,white,note);
    caption(dc,small_font,PAD,468,INNER,20,DT_LEFT,soft,L"410 × 502    /    RGB565    /    38 行双缓冲");
}
static void panel_paint(HDC target){
    HDC dc=CreateCompatibleDC(target);
    HBITMAP bitmap=CreateCompatibleBitmap(target,PANEL,HEIGHT);
    HGDIOBJ old=SelectObject(dc,bitmap);
    panel_content(dc);
    BitBlt(target,WIDTH,0,PANEL,HEIGHT,dc,0,0,SRCCOPY);
    SelectObject(dc,old);DeleteObject(bitmap);DeleteDC(dc);
}
static void export_frames(void){
    if(!perf.count){wcscpy(status_text,L"暂无数据");return;}
    wchar_t path[MAX_PATH];
    wcscpy(path,profile_path);
    wchar_t *base=wcsrchr(path,L'\\')+1;
    SYSTEMTIME t;GetLocalTime(&t);
    swprintf(base,MAX_PATH-(base-path),L"frames-%02u%02u%02u-%03u.csv",t.wHour,t.wMinute,t.wSecond,t.wMilliseconds);
    FILE *out=_wfopen(path,L"wb");
    if(out){
        csv_header(out);csv_frames(out,0);
        bool ok=!ferror(out);
        if(fclose(out)==0 && ok){swprintf(status_text,80,L"已保存至程序目录  %ls",base);return;}
    }
    wcscpy(status_text,L"保存失败，请检查程序目录写入权限");
}
static void panel_key(unsigned key){
    if(down || (run.active && key!='8'))return;
    status_text[0]=0;
    if(key=='8'){
        if(run.active){
            stop_trace(false);watch_show(HOME);
            wcscpy(status_text,L"回放已停止");
        }else if(!start_route(ROUTES))wcscpy(status_text,L"请先关闭手表提醒");
    }else if(key=='9')export_frames();
    else{
        if(key!='0')perf.mhz=key=='5'?40:key=='6'?80:0;
        reset_frames();
        run.limit=0;run.failed=false;
    }
    InvalidateRect(window,NULL,FALSE);
}
static void panel_click(int x,int y){
    x-=WIDTH+PAD;
    if(x<0 || x>=INNER)return;
    if(y>=PROFILE_Y && y<PROFILE_Y+36 && x%99<92)panel_key('5'+x/99);
    if(y>=ACTION_Y && y<ACTION_Y+37 && x%109<101)panel_key("890"[x/109]);
}
