// Silent desktop sink. Uses the same media scanner, stream decoder and controls.
// Virtual milliseconds let tests exercise real files independently of PC speed.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wchar.h>
#define ROOT_DIR "sdcard"
#define guard() ((void)0)
#define unguard() ((void)0)
static uint64_t ticks, next_frame, energy, emitted, last_track, track_frames;
uint64_t music_demo_last_track(void){return last_track;}
static bool output, held, fail_audio, missing;
void music_demo_missing(bool removed){missing=removed;}
static uint64_t now_ms(void){return ticks;}
static bool hold_io(bool on){held=on;return true;}
static bool present(void){
    DWORD a=GetFileAttributesA(ROOT_DIR);
    return !missing && a!=INVALID_FILE_ATTRIBUTES && (a&FILE_ATTRIBUTE_DIRECTORY);
}
static bool mount_media(void){return present();}
static void eject_media(void){}
static void close_output(void){
    if(output)last_track=track_frames;
    output=false;track_frames=0;
}
static unsigned sink_volume;
unsigned music_demo_volume(void){return sink_volume;}
static bool set_volume(unsigned v){sink_volume=v;return v<=100;}
static bool start_output(unsigned rate,unsigned vol){
    next_frame=ticks*1000;
    output=rate && !fail_audio && set_volume(vol);return output;
}
static bool emit_pcm(int16_t *samples,unsigned frames){
    for(unsigned i=0;i<frames;i++){
        if(samples[i*2]!=samples[i*2+1])return false;
        energy+=abs(samples[i*2]);
    }
    track_frames+=frames;emitted+=frames;
    next_frame+=1000000ULL*frames/decode_rate(stream);
    return output;
}
static void drain_output(unsigned rate){(void)rate;}
static FILE *open_track(const char *name){
    wchar_t path[MUSIC_PATH];
    if(!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,name,-1,path,MUSIC_PATH))return NULL;
    return _wfopen(path,L"rb");
}
static bool walk(const char *dir,unsigned level){
    wchar_t pattern[MUSIC_PATH+3];
    if(!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,dir,-1,pattern,MUSIC_PATH))return false;
    wcscat(pattern,L"/*");
    WIN32_FIND_DATAW f;
    HANDLE search=FindFirstFileW(pattern,&f);
    if(search==INVALID_HANDLE_VALUE)return GetLastError()==ERROR_FILE_NOT_FOUND;
    bool ok=true;
    do{
        if(f.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)continue;
        char utf8[1024];
        if(WideCharToMultiByte(CP_UTF8,0,f.cFileName,-1,utf8,sizeof utf8,NULL,NULL) &&
           !visit(dir,level,utf8,(f.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)!=0)){ok=false;break;}
    }while(!at_limit() && FindNextFileW(search,&f));
    FindClose(search);
    return ok;
}
static bool submit(command c){handle(c);return true;}
void music_demo_tick(unsigned ms){
    ticks+=ms;
    while(!wait_ms() && (info.seeking || next_frame<=ticks*1000))step();
    if(wait_ms()!=0 && wait_ms()!=UINT_MAX && ticks>=last_probe+2000)step();
}
// Limit header scans per GUI timer tick. Deterministic tests can still run
// the virtual clock to completion using music_demo_tick.
void music_demo_realtime(void){
    if(!info.seeking){music_demo_tick(20);return;}
    ticks+=20;
    for(unsigned i=0;i<8 && info.seeking;i++)step();
}
uint64_t music_demo_energy(void){return energy;}
uint64_t music_demo_frames(void){return emitted;}
bool music_demo_released(void){return !output && !held && !mounted && !stream && !file && !paths;}
void music_demo_fail_output(bool fail){fail_audio=fail;}
