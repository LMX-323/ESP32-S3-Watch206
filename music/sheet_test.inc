#include "cover.h"
void music_demo_write_fault(int stage);
static FILE *test_cover_open(const char *path){
    wchar_t name[MUSIC_PATH];
    if(!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,path,-1,name,MUSIC_PATH))return NULL;
    return _wfopen(name,L"rb");
}
static bool no_cancel(void){return false;}
static bool art_matches(unsigned i,bool pixels,const char *title){
    char path[MUSIC_PATH];
    if(!music_path(music_snapshot().generation,i,path))return false;
    music_cover *art=cover_read(path,test_cover_open,no_cancel);
    bool ok=art && !!art->pixels==pixels && (!title || (!strcmp(art->title,title) && !strcmp(art->artist,"声学测试")));
    cover_free(art);return ok;
}
static int sheets_test(bool reopen){
    FILE *out=fopen(reopen?"reopen.txt":"sheets.txt","w");if(!out)return 2;
#define SNAP music_snapshot()
#define CHECK_PL(x) do{int pass=!!(x);fprintf(out,"%s %s\n",pass?"PASS":"FAIL",#x);fflush(out);if(!pass){fclose(out);return 1;}}while(0)
    music_sheet s;
    wait_sim(450);swipe(170,360,0,-38);wait_sim(380);press(205,240);wait_sim(380);
    CHECK_PL(watch_current()==MUSIC && SNAP.count==8);
    if(reopen){
        CHECK_PL(SNAP.repeat==1 && SNAP.lists==1 && music_sheet_get(SNAP,0,&s));
        CHECK_PL(!strcmp(s.name,"电脑编辑") && s.count==3 && s.ids[0]==1 && s.ids[1]>=128 && s.ids[2]==0);
        press(249,73);press(190,129);wait_sim(320);
        CHECK_PL(save("missing-entry.png"));
        press(191,133);wait_sim(380);CHECK_PL(SNAP.index==1 && SNAP.source==0);
        press(325,420);CHECK_PL(SNAP.index==0 && SNAP.cursor==2);
        press(325,420);CHECK_PL(SNAP.index==1 && SNAP.cursor==0);
        music_demo_tick(9150);CHECK_PL(SNAP.index==0 && SNAP.cursor==2);
        music_send(MUSIC_STOP,0);
        uint8_t old=s.ids[0];s.ids[0]=s.ids[2];s.ids[2]=old;
        music_demo_write_fault(3);
        CHECK_PL(music_save(SNAP,0,&s,false) && SNAP.result<0 && SNAP.lists==1);
        music_demo_write_fault(1);
        CHECK_PL(music_save(SNAP,0,&s,false) && SNAP.result<0);
        CHECK_PL(music_sheet_get(SNAP,0,&s) && s.ids[0]==1);
        s.ids[0]=0;s.ids[2]=1;
        music_demo_write_fault(2);CHECK_PL(music_save(SNAP,0,&s,false) && SNAP.result<0);
        music_demo_write_fault(0);music_send(MUSIC_REFRESH,0);
        CHECK_PL(SNAP.lists==1 && music_sheet_get(SNAP,0,&s) && s.ids[0]==1 && s.ids[2]==0);
        CHECK_PL(music_save(SNAP,0,&s,false) && SNAP.result==1);
        music_send(MUSIC_REFRESH,0);
        CHECK_PL(music_sheet_get(SNAP,0,&s) && s.count==3 && s.ids[1]>=128);
        CHECK_PL(music_save(SNAP,0,&s,true) && SNAP.lists==0);
        music_send(MUSIC_REFRESH,0);
        CHECK_PL(!SNAP.lists && SNAP.count==8);
        for(unsigned i=0;i<32;i++){
            music_sheet many={.count=128};
            snprintf(many.name,sizeof many.name,"Mix%02u",i);
            for(int k=0;k<128;k++)many.ids[k]=k%2;
            if(!music_save(SNAP,MUSIC_ALL,&many,false) || SNAP.result!=1)return 20;
        }
        CHECK_PL(SNAP.lists==32 && music_save(SNAP,MUSIC_ALL,&s,false) && SNAP.result<0);
        music_send(MUSIC_REFRESH,0);CHECK_PL(SNAP.lists==32 && music_sheet_get(SNAP,31,&s) && s.count==128);
        press(354,80);wait_sim(300);press(246,76);wait_sim(250);press(160,135);wait_sim(200);
        press(348,76);wait_sim(300);
        px=158;py=132;down=true;wait_sim(650);
        for(int i=0;i<9;i++){py+=29;wait_sim(40);}
        wait_sim(550);down=false;wait_sim(350);press(346,76);wait_sim(350);
        CHECK_PL(music_sheet_get(SNAP,0,&s) && s.ids[0]==1 && s.ids[6]==1);
        press(350,75);press(343,440);press(279,312);wait_sim(400);
        CHECK_PL(SNAP.lists==31 && SNAP.count==8);
    }else{
        CHECK_PL(!SNAP.lists);
        CHECK_PL(art_matches(0,true,"暮色航线"));
        CHECK_PL(art_matches(1,true,NULL) && art_matches(6,true,NULL));
        CHECK_PL(art_matches(2,false,NULL) && art_matches(7,false,NULL));
        CHECK_PL(save("probe.png"));
        music_cover *png=cover_read("./probe.wav",test_cover_open,no_cancel);
        CHECK_PL(png && png->pixels);cover_free(png);
        // A result for the previous track must never attach to the new screen.
        music_send(MUSIC_SELECT,0);music_info first=SNAP;
        music_send(MUSIC_ART,first.serial);
        music_send(MUSIC_NEXT,0);music_send(MUSIC_ART,SNAP.serial);
        CHECK_PL(!music_take_cover(first));
        music_cover *fresh=music_take_cover(SNAP);
        CHECK_PL(fresh && fresh->pixels && !*fresh->title);cover_free(fresh);
        music_send(MUSIC_STOP,0);wait_sim(280);
        press(253,73);press(341,73);wait_sim(280);CHECK_PL(save("new-list.png"));
        press(111,224);press(349,74);wait_sim(250);
        press(161,249);press(161,130);press(161,186);wait_sim(260);CHECK_PL(save("pick.png"));
        press(349,74);wait_sim(1500);CHECK_PL(save("reorder.png"));
        px=160;py=130;down=true;wait_sim(680);
        for(int i=0;i<6;i++){py+=21;wait_sim(50);}
        wait_sim(150);down=false;wait_sim(260);
        CHECK_PL(save("reordered.png"));
        press(351,75);wait_sim(1600);
        CHECK_PL(SNAP.lists==1 && music_sheet_get(SNAP,0,&s) && s.count==3);
        CHECK_PL(!strcmp(s.name,"我的收藏") && s.ids[0]==0 && s.ids[1]==1 && s.ids[2]==2);
        CHECK_PL(save("songs.png"));
        press(350,73);press(148,446);press(303,433);wait_sim(280);
        press(68,268);press(110,268);press(148,268);
        CHECK_PL(save("keyboard.png"));
        press(350,75);press(350,75);press(350,75);wait_sim(400);
        CHECK_PL(music_sheet_get(SNAP,0,&s) && strlen(s.name)==3 && (unsigned char)s.name[0]<128);
        press(350,73);press(148,446);press(283,228);press(349,75);press(342,73);wait_sim(480);
        CHECK_PL(music_sheet_get(SNAP,0,&s) && !strcmp(s.name,"跑步音乐"));
        press(350,73);press(342,244);press(342,73);wait_sim(500);
        CHECK_PL(music_sheet_get(SNAP,0,&s) && s.count==2);
        press(352,74);press(249,446);press(291,312);press(345,70);wait_sim(470);
        CHECK_PL(music_sheet_get(SNAP,0,&s) && s.count==0);
        press(209,293);press(160,133);press(159,193);press(350,74);press(350,74);wait_sim(520);
        CHECK_PL(music_sheet_get(SNAP,0,&s) && s.count==2);
        press(64,73);wait_sim(400);CHECK_PL(save("my-lists.png"));
        press(160,133);press(160,133);wait_sim(400);
        CHECK_PL(SNAP.index==0 && SNAP.source==0 && SNAP.state==MUSIC_PLAYING);
        unsigned serial=SNAP.serial;
        press(52,81);wait_sim(350);CHECK_PL(SNAP.repeat==1);
        press(356,80);wait_sim(350);CHECK_PL(save("queue.png"));
        press(60,75);wait_sim(350);CHECK_PL(SNAP.source==0 && SNAP.serial==serial);
        CHECK_PL(!music_save(SNAP,MUSIC_ALL,&(music_sheet){.name="../bad"},false));
        CHECK_PL(music_save(SNAP,MUSIC_ALL,&s,false) && SNAP.result==-2);
        s.ids[0]=1;s.ids[1]=0;
        CHECK_PL(music_save(SNAP,0,&s,false) && SNAP.result==1 && SNAP.cursor==1 && SNAP.serial==serial);
        music_demo_tick(12500);CHECK_PL(SNAP.index==1 && SNAP.source==0);
        music_send(MUSIC_STOP,0);watch_show(HOME);wait_sim(500);CHECK_PL(music_demo_released());
    }
    fclose(out);return 0;
#undef SNAP
#undef CHECK_PL
}
