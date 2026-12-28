#include "decode.h"
#include <stdlib.h>
#include <limits.h>
#define DR_MP3_IMPLEMENTATION
#define DR_MP3_NO_STDIO
#define DRMP3_DATA_CHUNK_SIZE 24576
#define DR_WAV_IMPLEMENTATION
#define DR_WAV_NO_STDIO
#define DR_WAV_NO_WCHAR
#include "vendor/dr_mp3.h"
#include "vendor/dr_wav.h"

enum { SEEK_CAP=512, PREROLL=16 };
typedef struct {
    drmp3_seek_point points[SEEK_CAP];
    uint64_t recent[PREROLL],pcm;
    unsigned frames,count,stride;
    bool ready,advancing;
    uint64_t goal;
} mp3_index;
struct decoder {
    mp3_index *index;
    union { drmp3 mp3; drwav wav; } codec;
    FILE *file;
    bool is_mp3, invalid, estimate;
    unsigned channels, rate, budget;
    uint64_t frames, total;
};

// Limit the work a bogus tag or a stream of junk can force in one worker step.
static size_t read_bytes(void *ctx, void *dst, size_t n){
    decoder *d=ctx;
    if(!d->budget || d->invalid){d->invalid=true;return 0;}
    if(n>d->budget)n=d->budget;
    size_t got=fread(dst,1,n,d->file);
    d->budget-=got;
    if(ferror(d->file))d->invalid=true;
    return got;
}
static int seek_file(decoder *d,int offset,int origin){
    if(d->invalid || d->budget<64){d->invalid=true;return 0;}
    d->budget-=64;
    return fseek(d->file,offset,origin)==0;
}
static drmp3_bool32 seek_mp3(void *p,int offset,drmp3_seek_origin o){
    return seek_file(p,offset,o==DRMP3_SEEK_SET?SEEK_SET:o==DRMP3_SEEK_CUR?SEEK_CUR:SEEK_END);
}
static drwav_bool32 seek_wav(void *p,int offset,drwav_seek_origin o){
    return seek_file(p,offset,o==DRWAV_SEEK_SET?SEEK_SET:o==DRWAV_SEEK_CUR?SEEK_CUR:SEEK_END);
}
static drmp3_bool32 tell_mp3(void *p,drmp3_int64 *offset){
    *offset=ftell(((decoder*)p)->file);return *offset>=0;
}
static drwav_bool32 tell_wav(void *p,drwav_int64 *offset){
    *offset=ftell(((decoder*)p)->file);return *offset>=0;
}
void decode_close(decoder *d){
    if(!d)return;
    if(d->is_mp3)drmp3_uninit(&d->codec.mp3);
    else drwav_uninit(&d->codec.wav);
    free(d->index);
    free(d);
}
static bool supported_rate(unsigned hz){
    switch(hz){
        case 8000:case 11025:case 12000:case 16000:case 22050:
        case 24000:case 32000:case 44100:case 48000:return true;
        default:return false;
    }
}
decoder *decode_open(FILE *file,bool mp3){
    decoder *d=calloc(1,sizeof(*d));
    if(!d)return NULL;
    d->file=file;d->is_mp3=mp3;d->budget=128*1024;
    if(mp3){
        drmp3 *m=&d->codec.mp3;
        if(!drmp3_init(m,read_bytes,seek_mp3,tell_mp3,NULL,d,NULL)){free(d);return NULL;}
        d->channels=m->channels;d->rate=m->sampleRate;
        if(m->totalPCMFrameCount!=UINT64_MAX){
            uint64_t trim=(uint64_t)m->delayInPCMFrames+m->paddingInPCMFrames;
            if(m->totalPCMFrameCount>trim)d->total=m->totalPCMFrameCount-trim;
        }else{
            // Don't scan an entire unindexed MP3 before starting playback.
            unsigned kbps=drmp3_hdr_bitrate_kbps(m->decoder.header);
            if(kbps && m->streamLength<=LONG_MAX && m->streamLength>m->streamStartOffset){
                d->total=(m->streamLength-m->streamStartOffset)*d->rate/(125*kbps);
                d->estimate=true;
            }
        }
    }else{
        drwav *w=&d->codec.wav;
        if(!drwav_init(w,read_bytes,seek_wav,tell_wav,d,NULL)){free(d);return NULL;}
        d->rate=w->sampleRate;d->channels=w->channels;d->total=w->totalPCMFrameCount;
        if(w->translatedFormatTag!=DR_WAVE_FORMAT_PCM ||
           (w->bitsPerSample!=8 && w->bitsPerSample!=16 && w->bitsPerSample!=24 && w->bitsPerSample!=32) ||
           w->fmt.blockAlign!=w->channels*(w->bitsPerSample/8))d->invalid=true;
    }
    if(d->invalid || !supported_rate(d->rate) || (d->channels!=1 && d->channels!=2) ||
       !d->total || d->total>UINT32_MAX){
        decode_close(d);return NULL;
    }
    return d;
}
unsigned decode_rate(const decoder *d){return d->rate;}
unsigned decode_duration(const decoder *d,bool *estimate){
    *estimate=d->estimate;
    unsigned sec=(unsigned)((d->total+d->rate/2)/d->rate);
    return sec?sec:1;
}
unsigned decode_position(const decoder *d){
    return d->frames>=d->total?1000:(unsigned)(1000*d->frames/d->total);
}
// Incremental version of the header walk in the pinned dr_mp3 seek-table
// builder. No PCM synthesis here. Store pre-roll for the Layer III bit reservoir.
static int index_slice(decoder *d){
    drmp3 *m=&d->codec.mp3;
    mp3_index *ix=d->index;
    for(unsigned i=0;i<48;i++){
        uint64_t offset=m->streamCursor-m->dataSize;
        unsigned n=drmp3_decode_next_frame_ex(m,NULL,NULL,NULL);
        if(d->invalid || m->mp3FramesSkipped)return -1;
        if(!n){
            uint64_t trim=(uint64_t)m->delayInPCMFrames+m->paddingInPCMFrames;
            if(ix->pcm<=trim || ix->pcm>UINT32_MAX ||
               (!d->estimate && ix->pcm-trim<d->total))return -1;
            if(ix->count && !drmp3_bind_seek_table(m,ix->count,ix->points))return -1;
            d->total=ix->pcm-trim;d->estimate=false;
            ix->ready=true;return 1;
        }
        unsigned slot=ix->frames%PREROLL;
        if(ix->frames && !(ix->frames%ix->stride)){
            if(ix->count==SEEK_CAP){
                ix->count/=2;ix->stride*=2;
                for(unsigned j=0;j<ix->count;j++)ix->points[j]=ix->points[2*j+1];
            }
            if(!(ix->frames%ix->stride)){
                ix->points[ix->count++]=(drmp3_seek_point){
                    .seekPosInBytes=ix->recent[slot],.pcmFrameIndex=ix->pcm,
                    .mp3FramesToDiscard=PREROLL};
            }
        }
        ix->recent[slot]=offset;ix->frames++;ix->pcm+=n;
    }
    return 0;
}
int decode_seek(decoder *d,unsigned permille,uint64_t *frame){
    if(permille>1000)return -1;
    d->budget=192*1024;
    if(!permille && d->index && !d->index->ready){
        free(d->index);d->index=NULL;
    }
    if(d->is_mp3 && (permille || d->index)){
        if(!d->index){
            d->index=calloc(1,sizeof(*d->index));
            if(!d->index)return -2;
            d->index->stride=32;
            if(!drmp3_seek_to_pcm_frame(&d->codec.mp3,0))return -1;
        }
        if(!d->index->ready){
            int result=index_slice(d);
            if(result<=0)return result;
        }
    }
    uint64_t target=d->total*permille/1000;
    if(target==d->total)target--;
    if(!d->is_mp3){
        if(!drwav_seek_to_pcm_frame(&d->codec.wav,target))return -1;
    }else{
        drmp3 *m=&d->codec.mp3;
        mp3_index *ix=d->index;
        // Seek to the closest sparse entry, then yield between short batches
        // even on long recordings where the table has been decimated.
        if(!ix || !ix->advancing || ix->goal!=target){
            uint64_t start=0;
            if(ix){
                for(unsigned i=ix->count;i;i--){
                    uint64_t raw=ix->points[i-1].pcmFrameIndex;
                    if(raw<=target+m->delayInPCMFrames && raw>m->delayInPCMFrames){
                        start=raw-m->delayInPCMFrames;break;
                    }
                }
                ix->goal=target;ix->advancing=true;
            }
            d->budget=192*1024;
            if(!drmp3_seek_to_pcm_frame(m,start))return -1;
        }
        uint64_t cursor=drmp3_get_cursor_in_pcm_frames(m);
        if(cursor>target)return -1;
        uint64_t skip=target-cursor;
        if(skip>9216)skip=9216;
        if(skip && drmp3_read_pcm_frames_s16(m,skip,NULL)!=skip)return -1;
        if(cursor+skip<target)return 0;
        if(ix)ix->advancing=false;
    }
    if(d->invalid)return -1;
    *frame=d->frames=target;
    return 1;
}
int decode_read(decoder *d,int16_t *pcm,unsigned frames){
    d->budget=96*1024;
    int n=d->is_mp3?(int)drmp3_read_pcm_frames_s16(&d->codec.mp3,frames,pcm)
                   :(int)drwav_read_pcm_frames_s16(&d->codec.wav,frames,pcm);
    if(d->invalid || (!n && (!d->frames || (!d->estimate && d->frames<d->total))))return -1;
    for(int i=n-1;i>=0;--i){
        int sample=d->channels==1?pcm[i]:((int)pcm[2*i]+pcm[2*i+1])/2;
        pcm[2*i]=pcm[2*i+1]=(int16_t)sample;
    }
    d->frames+=n;
    return n;
}
