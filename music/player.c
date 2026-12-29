#include "music.h"
#include "watch.h"
#include "decode.h"
#include "cover.h"
#include "catalog_mem.h"
#include <stdatomic.h>
#include <limits.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

typedef struct {music_op op;unsigned index,generation,serial;} command;
static music_info info,published;
static unsigned seek_target,applied_volume;
static char **paths, **catalog;
static bool mounted, visible;
static unsigned seen;
static void find_sheet(const char *dir,const char *name);
static void media_pump(void);
static uint64_t played, last_probe, paused_at;
static decoder *stream;
static FILE *file;

static bool visit(const char *dir,unsigned level,const char *name,bool folder);
static bool finding;
static unsigned inspected;
static bool at_limit(void){return finding?inspected>=512:(seen>=4096 || info.count>=MUSIC_CAP);}
static void handle(command c);
static void step(void);
static unsigned wait_ms(void);

#ifdef ESP_PLATFORM
#include "battery_monitor.h"
#include "transfer.h"
#include "esp.inc"
#elif defined(WATCH206_HOST_POSIX)
#include "posix_test.inc"
#else
#include "desktop.inc"
#endif

static FILE *open_track_file(const char *name){return open_track(name);}
#include "sheets.inc"
#include "media.inc"

// Only this small publication and one bounded path copy are synchronized.
// The worker never mutates paths while they are visible to the UI.
static void publish(void){
    guard();
    published=info;
    catalog=info.state==MUSIC_SCAN?NULL:paths;
    unguard();
}
music_info music_snapshot(void){
    guard();music_info copy=published;unguard();return copy;
}
bool music_path(unsigned generation,unsigned i,char out[MUSIC_PATH]){
    guard();
    bool ok=catalog && generation==published.generation && i<published.count;
    if(ok)strcpy(out,catalog[i]);
    unguard();
    if(!ok)out[0]=0;
    return ok;
}
#ifdef ESP_PLATFORM
static atomic_bool handed_off,handoff_queued,monitor_music_busy;
static atomic_int monitor_result;
static char monitor_csv[BAT_CSV_CAP];
bool battery_tf_busy(void){return transfer_active() || atomic_load(&monitor_music_busy);}
bat_tf_state battery_tf_result(void){return atomic_load(&monitor_result);}
bool battery_tf_request(const char *csv){
    if(battery_tf_busy() || atomic_load(&monitor_result)==BAT_TF_PENDING)return false;
    size_t n=strlen(csv);if(n>=sizeof monitor_csv)return false;
    memcpy(monitor_csv,csv,n+1);atomic_store(&monitor_result,BAT_TF_PENDING);
    // Invalidate stale handoff acknowledgement before the transfer thread can claim TF.
    atomic_store(&handed_off,false);
    if(!submit((command){.op=MUSIC_BATTERY})){atomic_store(&monitor_result,BAT_TF_ERROR);return false;}
    return true;
}
static void monitor_write(void){
    bat_tf_state result=BAT_TF_BUSY;
    if(!transfer_active() && !visible && !mounted && !stream && !media_pending()){
        result=BAT_TF_ERROR;
        if(hold_io(true)){
            if(!mount_media())result=BAT_TF_NO_CARD;
            else {
                static const char header[]="utc_ms,uptime_ms,percent,mV,state,screen_on_ms,screen_off_ms,aod_ms,light_sleep_ms,screen_wakes,wifi_ms,ble_ms\n";
                FILE *csv=fopen(ROOT_DIR "/watch206-battery.csv","ab+");
                if(csv){
                    bool ok=fseek(csv,0,SEEK_END)==0;
                    long bytes=ok?ftell(csv):-1;
                    ok=ok && bytes>=0 && bytes<8L*1024*1024;
                    if(ok && !bytes)ok=fwrite(header,1,sizeof header-1,csv)==sizeof header-1;
                    size_t n=strlen(monitor_csv);
                    if(ok && n)ok=fwrite(monitor_csv,1,n,csv)==n;
                    if(fclose(csv))ok=false;
                    if(ok)result=BAT_TF_READY;
                }
                eject_media();
            }
            hold_io(false);
        }
    }
    atomic_store(&monitor_result,result);
}
bool music_release_card(void){
    if(!inbox || atomic_load(&handed_off))return true;
    if(!atomic_exchange(&handoff_queued,true) && !submit((command){.op=MUSIC_HANDOFF}))
        atomic_store(&handoff_queued,false);
    return false;
}
#endif
bool music_send(music_op op,unsigned index){
#ifdef ESP_PLATFORM
    if(op==MUSIC_ENTER){atomic_store(&handed_off,false);atomic_store(&monitor_music_busy,true); }
#endif
    if(op==MUSIC_SEEK || op==MUSIC_SAVE || op==MUSIC_FROM_LIST)return false;
    bool ok=submit((command){op,index,music_snapshot().generation,0});
#ifdef ESP_PLATFORM
    if(op==MUSIC_ENTER && !ok)atomic_store(&monitor_music_busy,false);
#endif
    return ok;
}
bool music_select(unsigned generation,unsigned index){
    return submit((command){MUSIC_SELECT,index,generation,0});
}
bool music_seek(music_info token,unsigned permille){
    return permille<=1000 && submit((command){MUSIC_SEEK,permille,token.generation,token.serial});
}
static bool open_output(void){
    applied_volume=system_volume();
    return start_output(decode_rate(stream),applied_volume);
}
static void close_track(void){
    info.seeking=false;
    close_output();
    decode_close(stream);stream=NULL;
    if(file){fclose(file);file=NULL;}
}
static void discard(music_state state){
    close_track();
    media_drain();
    if(mounted){eject_media();mounted=false;}
    char **old=paths;unsigned n=info.count;
    paths=NULL;
    info=(music_info){.source=MUSIC_ALL,.repeat=info.repeat,.state=state,.generation=info.generation+1};
    publish();
    clear_sheets();
    for(unsigned i=0;i<n;i++)free(old[i]);
    free(old);
}
static bool visit(const char *dir,unsigned level,const char *name,bool folder){
    if(finding){inspected++;if(!folder)find_sheet(dir,name);return true;}
    seen++;
    if(name[0]=='.' || !strcasecmp(name,"System Volume Information"))return true;
    const char *ext=strrchr(name,'.');
    if(!folder && (!ext || (strcasecmp(ext,".mp3") && strcasecmp(ext,".wav"))))return true;
    char path[MUSIC_PATH];
    if(snprintf(path,sizeof path,"%s/%s",dir,name)>=(int)sizeof path){
        info.limited=true;return true;
    }
    if(folder){
        if(level>=3){info.limited=true;return true;}
        return walk(path,level+1);
    }
    char *s=catalog_dup(path);
    if(!s){info.limited=true;return true;}
    paths[info.count++]=s;
    return true;
}
static int compare(const void *a,const void *b){
    return strcasecmp(*(char *const*)a,*(char *const*)b);
}
static void scan(void){
    discard(MUSIC_SCAN);
    if(!mount_media()){info.state=MUSIC_NO_CARD;return;}
    mounted=true;seen=0;
    paths=catalog_calloc(MUSIC_CAP,sizeof(*paths));
    if(!paths){discard(MUSIC_NO_MEMORY);return;}
    books=catalog_calloc(MUSIC_LISTS,sizeof(*books));
    if(books && pl_exists(PLDIR) && pl_dir()){
        finding=true;inspected=0;walk(PLDIR,0);finding=false;
    }
    if(!walk(ROOT_DIR,0) || !present()){discard(MUSIC_REMOVED);return;}
    qsort(paths,info.count,sizeof(*paths),compare);
    info.limited|=at_limit();
    read_sheets();
    info.state=info.count?MUSIC_READY:MUSIC_EMPTY;
    last_probe=now_ms();
}
static void fail_track(music_state error){
    close_track();
    if(!present())discard(MUSIC_REMOVED);
    else info.state=error;
}
static void play(unsigned i){
    close_track();
    cancel_cover();
    info.serial++;info.position=0;info.index=i;info.state=MUSIC_OPENING;
    info.seconds=info.duration=0;played=0;info.estimate=false;
    publish();
    if(!present()){discard(MUSIC_REMOVED);return;}
    file=open_track(paths[i]);
    if(!file){fail_track(MUSIC_INVALID);return;}
    errno=0;
    stream=decode_open(file,!strcasecmp(strrchr(paths[i],'.'),".mp3"));
    if(!stream){fail_track(errno==ENOMEM?MUSIC_NO_MEMORY:MUSIC_INVALID);return;}
    info.duration=decode_duration(stream,&info.estimate);
    if(!open_output()){fail_track(MUSIC_OUTPUT);return;}
    info.state=MUSIC_PLAYING;
    last_probe=now_ms();
}
static bool advance(int direction,bool wrap){
    music_sheet *sheet=info.source<MUSIC_ALL?&books[info.source].data:NULL;
    int n=sheet?(int)sheet->count:(int)info.count;
    int row=(int)info.cursor;
    for(int i=0;i<n;i++){
        row+=direction;
        if(row<0 || row>=n){
            if(!wrap)break;
            row=direction>0?0:n-1;
        }
        unsigned index=sheet?sheet->ids[row]:(unsigned)row;
        if(index<info.count){info.cursor=row;play(index);return true;}
    }
    return false;
}
static void pause_track(void){
    if(info.state!=MUSIC_PLAYING)return;
    close_output();info.state=MUSIC_PAUSED;paused_at=now_ms();
}
static void process(command c){
    if(c.op==MUSIC_ENTER){
        visible=true;
        if(c.index<=2)info.repeat=c.index;
        if(!mounted)scan();
        return;
    }
    if(c.op==MUSIC_LEAVE){visible=false;cancel_cover();return;}
    if(c.op==MUSIC_SAVE){start_save(c);return;}
    if(c.op==MUSIC_INTERRUPT){pause_track();return;}
    if(c.op==MUSIC_REFRESH){if(visible && c.generation==info.generation)scan();return;}
    if(!info.count || c.generation!=info.generation)return;
    switch(c.op){
    case MUSIC_ART:
        if(visible && c.index==info.serial)want_cover();
        break;
    case MUSIC_SELECT:
        if(c.index<info.count){
            info.source=MUSIC_ALL;info.cursor=c.index;
            if(info.index!=c.index || !stream)play(c.index);
        }
        break;
    case MUSIC_FROM_LIST:{
        unsigned list=c.index>>8,row=c.index&255;
        if(c.serial!=info.revision || list>info.lists || !list)break;
        music_sheet *s=&books[list-1].data;
        if(row<s->count && s->ids[row]<info.count){
            unsigned i=s->ids[row];
            info.source=list-1;info.cursor=row;
            if(i!=info.index || !stream)play(i);
        }
        break;
    }
    case MUSIC_PREV:advance(-1,true);break;
    case MUSIC_NEXT:advance(1,true);break;
    case MUSIC_TOGGLE:
        if(info.state==MUSIC_PLAYING)pause_track();
        else if(info.state==MUSIC_PAUSED){
            if(!present())discard(MUSIC_REMOVED);
            else if(info.seeking || open_output())info.state=MUSIC_PLAYING;
            else fail_track(MUSIC_OUTPUT);
        }else play(info.index);
        break;
    case MUSIC_STOP:
        close_track();info.state=MUSIC_READY;info.position=info.seconds=info.duration=0;info.estimate=false;break;
    case MUSIC_SEEK:
        if(c.serial!=info.serial || !stream ||
           (info.state!=MUSIC_PAUSED && info.state!=MUSIC_PLAYING))break;
        close_output();
        info.seeking=true;seek_target=info.position=c.index;
        info.seconds=(uint64_t)c.index*info.duration/1000;
        break;
    case MUSIC_REPEAT:if(c.index<=2)info.repeat=c.index;break;
    default:break;
    }
}
static void finish_step(void){
    media_pump();
    if(!visible && mounted && !stream && !media_pending())discard(MUSIC_IDLE);
    if(!info.seeking && info.state!=MUSIC_PLAYING && !media_pending())hold_io(false);
    publish();
#ifdef ESP_PLATFORM
    atomic_store(&monitor_music_busy,visible || mounted || stream || media_pending());
#endif
}
static void handle(command c){
#ifdef ESP_PLATFORM
    if(c.op==MUSIC_BATTERY){monitor_write();return;}
    if(c.op==MUSIC_HANDOFF){
        visible=false;discard(MUSIC_IDLE);hold_io(false);
        atomic_store(&monitor_music_busy,false);atomic_store(&handed_off,true);atomic_store(&handoff_queued,false);return;
    }
    if(c.op==MUSIC_ENTER)atomic_store(&handed_off,false);
#endif
    if(!hold_io(true)){
        if(c.op==MUSIC_SAVE)atomic_store(&reserved,false);
        discard(MUSIC_NO_MEMORY);return;
    }
    process(c);finish_step();
}
static unsigned wait_ms(void){
    if(info.seeking || info.state==MUSIC_PLAYING)return 0;
    if(media_pending())return 30;
    return mounted?2000:UINT_MAX;
}
static void step(void){
    if(!hold_io(true)){discard(MUSIC_NO_MEMORY);return;}
    media_pump();
    uint64_t now=now_ms();
    if(mounted && now-last_probe>=2000){
        last_probe=now;
        if(!present()){discard(MUSIC_REMOVED);finish_step();return;}
    }
    if(!visible && info.state==MUSIC_PAUSED && now-paused_at>=60000)discard(MUSIC_IDLE);
    if(info.seeking){
        int result=decode_seek(stream,seek_target,&played);
        if(!result)return;
        info.seeking=false;
        if(result<0)fail_track(result==-2?MUSIC_NO_MEMORY:MUSIC_INVALID);
        else{
            info.seconds=played/decode_rate(stream);
            info.position=decode_position(stream);
            info.duration=decode_duration(stream,&info.estimate);
            if(info.state==MUSIC_PLAYING && !open_output())fail_track(MUSIC_OUTPUT);
        }
        finish_step();return;
    }
    if(info.state!=MUSIC_PLAYING){finish_step();return;}
    unsigned volume=system_volume();
    if(volume!=applied_volume){
        if(!set_volume(volume)){fail_track(MUSIC_OUTPUT);finish_step();return;}
        applied_volume=volume;
    }
    int16_t pcm[512*2];
    int frames=decode_read(stream,pcm,512);
    if(frames<0)fail_track(MUSIC_INVALID);
    else if(frames){
        if(!emit_pcm(pcm,(unsigned)frames))fail_track(MUSIC_OUTPUT);
        else{
            played+=frames;
            unsigned seconds=played/decode_rate(stream);
            unsigned position=decode_position(stream);
            if(info.seconds==seconds && info.position==position)return;
            info.position=position;
            info.seconds=seconds;
        }
    }else{
        drain_output(decode_rate(stream));
        unsigned rate=decode_rate(stream);
        unsigned sec=(unsigned)((played+rate/2)/rate);
        info.position=1000;info.duration=info.seconds=sec?sec:1;
        info.estimate=false;
        close_track();
        if(info.repeat==2)play(info.index);
        else if(!advance(1,info.repeat==1))info.state=MUSIC_END;
    }
    finish_step();
}
