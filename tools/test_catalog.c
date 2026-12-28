#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <sys/stat.h>
#include "music.h"
#include "catalog_mem.h"
unsigned system_volume(void){return 50;}
static void f(const char *name,const char *data){FILE *p=fopen(name,"wb");assert(p);assert(fputs(data,p)>=0);assert(!fclose(p));}
int main(void){
    assert(!catalog_calloc(SIZE_MAX,2));assert(!catalog_calloc(0,4));
    assert(!mkdir("sdcard",0775));assert(!mkdir("sdcard/Music",0775));assert(!mkdir("sdcard/Playlists",0775));
    char path[256];
    for(unsigned i=0;i<MUSIC_CAP;i++){snprintf(path,sizeof path,"sdcard/Music/测试%03u.wav",i);f(path,"catalog only");}
    for(unsigned i=0;i<MUSIC_LISTS;i++){
        snprintf(path,sizeof path,"sdcard/Playlists/列表%02u.m3u8",i);
        FILE *p=fopen(path,"wb");assert(p);fputs("#EXTM3U\n",p);
        for(unsigned j=0;j<4;j++)fprintf(p,"../Music/missing%u.wav\n",j);
        fputs("../Music/测试000.wav\n",p);fclose(p);
    }
    music_info stale={0};
    for(unsigned i=0;i<20;i++){
        assert(music_send(MUSIC_ENTER,0));music_info s=music_snapshot();
        assert(s.state==MUSIC_READY && s.count==MUSIC_CAP && s.lists==MUSIC_LISTS);
        assert(music_path(s.generation,0,path) && strstr(path,"测试000.wav"));
        music_sheet sheet;assert(music_sheet_get(s,0,&sheet)&&sheet.count==5&&sheet.ids[4]==0);
        assert(music_missing_path(s,0,sheet.ids[0],path) && strstr(path,"missing0.wav"));
        if(i)assert(!music_path(stale.generation,0,path));
        stale=s;
        assert(music_send(MUSIC_LEAVE,0));s=music_snapshot();
        assert(s.state==MUSIC_IDLE && !s.count && s.generation!=stale.generation);
        assert(!music_path(stale.generation,0,path));
    }
    printf("PASS catalog 128 tracks, 32 playlists, 4 missing entries each, 20 open/close cycles, UTF-8, stale-generation protection, allocation overflow guard\n");
}
