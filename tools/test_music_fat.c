// Host-only FatFs integration. All sectors are in this process's private RAM.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ff.h"
#include "diskio.h"


enum { SECTORS=131072, SECTOR=512 };
static unsigned char ram[SECTORS][SECTOR];
static int removed;
PARTITION VolToPart[FF_VOLUMES]={{0,0}};
void *ff_memalloc(unsigned size){return malloc(size);}
void ff_memfree(void *p){free(p);}
DWORD get_fattime(void){return (46u<<25)|(12<<21)|(1<<16);}
int ff_mutex_create(int v){return 1;}
int ff_mutex_take(int v){return 1;}
void ff_mutex_delete(int v){}
void ff_mutex_give(int v){}
DSTATUS disk_initialize(BYTE drive){return removed?STA_NODISK|STA_NOINIT:0;}
DSTATUS disk_status(BYTE drive){return disk_initialize(drive);}
DRESULT disk_read(BYTE d,BYTE *dst,LBA_t lba,UINT n){
    assert(d==0 && lba<SECTORS && n<=SECTORS-lba);
    if(removed)return RES_NOTRDY;
    memcpy(dst,ram[lba],n*SECTOR);return RES_OK;
}
DRESULT disk_write(BYTE d,const BYTE *src,LBA_t lba,UINT n){
    assert(d==0 && lba<SECTORS && n<=SECTORS-lba);
    if(removed)return RES_NOTRDY;
    memcpy(ram[lba],src,n*SECTOR);return RES_OK;
}
DRESULT disk_ioctl(BYTE d,BYTE cmd,void *buf){
    if(removed)return RES_NOTRDY;
    switch(cmd){
    case GET_SECTOR_COUNT:*(LBA_t*)buf=SECTORS;break;
    case GET_SECTOR_SIZE:*(WORD*)buf=SECTOR;break;
    case GET_BLOCK_SIZE:*(DWORD*)buf=1;break;
    case CTRL_SYNC:case CTRL_TRIM:break;
    default:return RES_PARERR;
    }
    return RES_OK;
}
int main(int argc,char **argv){
    assert(argc==2);
    FATFS fs;
    FIL f;
    FILINFO entry;
    const char *path="0:/Music/中文长文件名测试样本 01.wav";
    static BYTE work[8192],data[32768];
    UINT written,got;
    MKFS_PARM options={.fmt=FM_FAT32|FM_SFD,.au_size=512};
    assert(f_mkfs("0:",&options,work,sizeof work)==FR_OK);
    assert(f_mount(&fs,"0:",1)==FR_OK && fs.fs_type==FS_FAT32);
    assert(f_mkdir("0:/Music")==FR_OK && f_open(&f,path,FA_WRITE|FA_CREATE_NEW)==FR_OK);
    FILE *src=fopen(argv[1],"rb");assert(src);
    unsigned n=fread(data,1,sizeof data,src);assert(n==16044);fclose(src);
    assert(f_write(&f,data,n,&written)==FR_OK && written==n && f_close(&f)==FR_OK);
    assert(f_mount(NULL,"0:",0)==FR_OK && f_mount(&fs,"0:",1)==FR_OK);
    assert(f_stat(path,&entry)==FR_OK && entry.fsize==n && !strcmp(entry.fname,strrchr(path,'/')+1));
    const char *list="0:/Playlists/跑步音乐.m3u8",*bak="0:/Playlists/跑步音乐.m3u8.tf4-bak";
    const char *tmp="0:/Playlists/跑步音乐.m3u8.tf4-tmp";
    const char body[]="#EXTM3U\n../Music/中文长文件名测试样本 01.wav\n";
    assert(f_mkdir("0:/Playlists")==FR_OK);
    assert(f_open(&f,tmp,FA_WRITE|FA_CREATE_NEW)==FR_OK);
    assert(f_write(&f,body,sizeof body-1,&written)==FR_OK && written==sizeof body-1);
    assert(f_sync(&f)==FR_OK && f_close(&f)==FR_OK && f_rename(tmp,list)==FR_OK);
    assert(f_rename(list,bak)==FR_OK && f_mount(NULL,"0:",0)==FR_OK);
    assert(f_mount(&fs,"0:",1)==FR_OK && f_stat(list,&entry)==FR_NO_FILE);
    assert(f_rename(bak,list)==FR_OK && f_open(&f,list,FA_READ)==FR_OK);
    char saved[sizeof body];
    assert(f_read(&f,saved,sizeof saved,&got)==FR_OK && got==sizeof body-1 && !memcmp(saved,body,got));
    assert(f_close(&f)==FR_OK && f_unlink(list)==FR_OK);
    puts("PASS FatFs UTF-8 M3U8, temporary file, sync, rename, interrupted commit recovery, unlink");
    assert(f_open(&f,path,FA_READ)==FR_OK);
    BYTE check[32768];
    assert(f_read(&f,check,sizeof check,&got)==FR_OK && got==n && !memcmp(check,data,n));
    assert(f_lseek(&f,0)==FR_OK);
    removed=1;
    assert(f_read(&f,check,1024,&got)!=FR_OK);
    removed=0;
    assert(f_mount(NULL,"0:",0)==FR_OK);
    puts("PASS FatFs FAT32 in RAM, 512-byte sectors, UTF-8 LFN, write/remount/read 16044 bytes, removal fault");
}
