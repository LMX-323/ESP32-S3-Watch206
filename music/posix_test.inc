// Silent desktop sink. Uses the same media scanner, stream decoder and controls.
// Virtual milliseconds let tests exercise real files independently of PC speed.
#include <sys/stat.h>
#include <dirent.h>
#include <unistd.h>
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
    struct stat st;return !missing && !lstat(ROOT_DIR,&st) && S_ISDIR(st.st_mode);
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
static FILE *open_track(const char *name){return fopen(name,"rb");}
static bool walk(const char *dir,unsigned level){
    DIR *d=opendir(dir);if(!d)return false;
    bool ok=true;
    while(!at_limit()){
        errno=0;struct dirent *e=readdir(d);if(!e){ok=errno==0;break;}
        if(!strcmp(e->d_name,".") || !strcmp(e->d_name,".."))continue;
        char path[MUSIC_PATH+512];int n=snprintf(path,sizeof path,"%s/%s",dir,e->d_name);
        struct stat st;if(n<0 || (size_t)n>=sizeof path || lstat(path,&st) || S_ISLNK(st.st_mode))continue;
        if(!visit(dir,level,e->d_name,S_ISDIR(st.st_mode))){ok=false;break;}
    }
    closedir(d);return ok;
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
