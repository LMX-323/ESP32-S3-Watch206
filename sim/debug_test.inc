{
    CHECK(!dbg.on&&!dbg.held&&!dbg.preview);
    watch_data saved_model=model;
    LARGE_INTEGER hz,start,end;
    QueryPerformanceFrequency(&hz);
    HDC dc=CreateCompatibleDC(NULL);
    BITMAPINFO bi={0};
    bi.bmiHeader=(BITMAPINFOHEADER){.biSize=sizeof(BITMAPINFOHEADER),
        .biWidth=WIDTH,.biHeight=-HEIGHT,.biPlanes=1,.biBitCount=32};
    void *bits=NULL;
    HBITMAP bmp=CreateDIBSection(dc,&bi,DIB_RGB_COLORS,&bits,NULL,0);
    CHECK(dc&&bmp&&bits);
    HGDIOBJ old=SelectObject(dc,bmp);
    unsigned area[2];
    for(int mode=0;mode<2;mode++){
        if(mode){
            CHECK(dbg_key(VK_F1,&model)&&dbg.on);
            dbg_key(VK_F2,&model);dbg_key(VK_F3,&model);
            for(int j=0;j<70;j++)dbg_touch(50+j,200+j,j<69);
            CHECK(dbg.n==64&&!dbg.tracking);
        }
        flushed=0;
        QueryPerformanceCounter(&start);
        for(int j=0;j<20;j++){
            watch_show(j%2?HOME:CONTROL);wait_sim(80);
            memcpy(bits,pixels,sizeof pixels);
            dbg_paint(dc);GdiFlush();
        }
        QueryPerformanceCounter(&end);
        area[mode]=flushed;
        fprintf(out,"Debug %s 20 page renders + DIB paints %.3f ms %u pixels\n",
            mode?"on":"off",1000.0*(end.QuadPart-start.QuadPart)/hz.QuadPart,flushed);
    }
    CHECK(area[0]>0&&area[1]==area[0]);
    CHECK(dbg.frames>=20&&dbg.area>0&&dbg.ms>=0);
    CHECK(memcmp(bits,pixels,sizeof pixels)!=0);
    memcpy(baseline,pixels,sizeof pixels);
    dbg_key(VK_F10,&model);dbg_key(VK_F12,&model);dbg_paint(dc);GdiFlush();
    CHECK(dbg.preview&&dbg.dpi==97&&!memcmp(baseline,pixels,sizeof pixels));
    dbg_key(VK_F11,&model);dbg_key(VK_F10,&model);
    watch_show(SETTINGS);wait_sim(100);flushed=0;
    model.second=(model.second+1)%60;watch_update(&model);wait_sim(80);
    CHECK(flushed==0);
    model.hour=23;model.minute=59;
    dbg_key(VK_F4,&model);dbg_key(VK_F6,&model);
    CHECK(dbg.held&&model.hour==0&&model.minute==0);
    sample_clock();CHECK(model.hour==0&&model.minute==0);
    dbg_key(VK_F5,&model);CHECK(model.hour==23&&model.minute==59);
    for(int j=0;j<21;j++)dbg_key(VK_F7,&model);
    CHECK(model.battery==0);
    for(int j=0;j<21;j++)dbg_key(VK_F8,&model);
    CHECK(model.battery==100);
    unsigned notices=system_count();
    CHECK(dbg_key(VK_F9,&model)&&system_count()==(notices<8?notices+1:8)&&system_unread()>0);
    watch_sleep(true);wait_sim(80);
    memcpy(bits,pixels,sizeof pixels);dbg_paint(dc);GdiFlush();
    CHECK(!memcmp(bits,pixels,sizeof pixels)&&dbg_key(VK_F7,&model)&&model.battery==100);
    watch_sleep(false);dbg_key(VK_F1,&model);
    CHECK(!dbg.on&&!dbg.held&&!dbg.trace&&!dbg.safe);
    model=saved_model;watch_update(&model);watch_show(HOME);wait_sim(100);
    SelectObject(dc,old);DeleteObject(bmp);DeleteDC(dc);
    CHECK(lv_mem_test()==LV_RESULT_OK);
}
