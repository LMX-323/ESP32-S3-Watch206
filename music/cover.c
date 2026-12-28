#include "cover.h"
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
static void *ext_alloc(size_t n){
    const uint32_t caps=MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT;
    const size_t reserve=512u*1024u;
    size_t free_now=heap_caps_get_free_size(caps);
    if(n>free_now || free_now-n<reserve || n>heap_caps_get_largest_free_block(caps))return NULL;
    return heap_caps_malloc(n,caps);
}
#else
#define ext_alloc(n) malloc(n)
#endif

// Single media worker. Bound decoder workspace even for malformed compressed data.
enum { DECODER_LIMIT=4608*1024, ART_LIMIT=1536*1024, TAG_LIMIT=8*1024*1024 };
typedef union {size_t bytes;max_align_t align;} allocation;
static size_t used;
static void *art_alloc(size_t size){
    if(size>DECODER_LIMIT-used)return NULL;
    allocation *a=ext_alloc(sizeof(*a)+size);
    if(!a)return NULL;
    a->bytes=size;used+=size;return a+1;
}
static void art_release(void *p){
    if(p){allocation *a=(allocation*)p-1;used-=a->bytes;free(a);}
}
static void *art_resize(void *p,size_t n){
    if(!p)return art_alloc(n);
    void *q=art_alloc(n);
    if(q){
        size_t sz=((allocation*)p-1)->bytes;
        memcpy(q,p,sz<n?sz:n);art_release(p);
    }
    return q;
}
#define STBI_MALLOC art_alloc
#define STBI_FREE art_release
#define STBI_REALLOC art_resize
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_NO_SIMD
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STBI_MAX_DIMENSIONS 4096
#define STB_IMAGE_IMPLEMENTATION
#include "src/libs/gltf/stb_image/stb_image.h"

// Use LVGL's TJpgDec in this translation unit when not already linked.
// Its MCU callback emits BGR888, so even a large baseline JPEG only needs
// the destination framebuffer, a mapping table and a small work pool.
#include "src/lv_conf_internal.h"
#if LV_USE_TJPGD
#include "src/libs/tjpgd/tjpgd.h"
#else
#undef LV_USE_TJPGD
#define LV_USE_TJPGD 1
#include "src/libs/tjpgd/tjpgd.c"
#endif
typedef struct {
    const uint8_t *data;
    size_t left;
    bool (*cancel)(void);
    uint16_t *frame,x[410],y[502];
} jpeg_job;
static size_t jpeg_input(JDEC *jd,uint8_t *buf,size_t n){
    jpeg_job *j=jd->device;
    if(j->cancel())return 0;
    if(n>j->left)n=j->left;
    if(buf)memcpy(buf,j->data,n);
    j->left-=n;j->data+=n;return n;
}
static int start_at(const uint16_t *map,int n,int src){
    int lo=0;
    while(lo<n){int m=(lo+n)/2;if(map[m]<src)lo=m+1;else n=m;}
    return lo;
}
static int jpeg_output(JDEC *jd,void *buf,JRECT *r){
    jpeg_job *j=jd->device;
    if(j->cancel())return 0;
    int x0=start_at(j->x,410,r->left),y0=start_at(j->y,502,r->top);
    for(int y=y0;y<502 && j->y[y]<=r->bottom;y++){
        int row=(j->y[y]-r->top)*(r->right+1-r->left);
        for(int x=x0;x<410 && j->x[x]<=r->right;x++){
            uint8_t *p=(uint8_t*)buf+3*(row+j->x[x]-r->left);
            j->frame[410*y+x]=(p[2]>>3)<<11 | (p[1]>>2)<<5 | p[0]>>3;
        }
    }
    return 1;
}
static uint16_t *jpeg_frame(const uint8_t *data,size_t bytes,bool (*cancel)(void)){
    jpeg_job j={.data=data,.left=bytes,.cancel=cancel};
    JDEC decoder;
    void *pool=ext_alloc(8192);
    if(!pool)return NULL;
    if(jd_prepare(&decoder,jpeg_input,pool,8192,&j)==JDR_OK){
        int w=decoder.width,h=decoder.height,cw=w,ch=h;
        if(w>0 && h>0 && w<=4096 && h<=4096 && w*h<=4194304){
            if(w*502>h*410)cw=(h*410+501)/502;else ch=(w*502+409)/410;
            for(int x=0;x<410;x++)j.x[x]=(w-cw)/2+(2*x+1)*cw/820;
            for(int y=0;y<502;y++)j.y[y]=(h-ch)/2+(2*y+1)*ch/1004;
            j.frame=ext_alloc(410*502*sizeof(uint16_t));
            if(j.frame && jd_decomp(&decoder,jpeg_output,0)!=JDR_OK){free(j.frame);j.frame=NULL;}
        }
    }
    free(pool);return j.frame;
}
static uint16_t *decode_picture(FILE *f,size_t bytes,bool (*cancel)(void)){
    if(!bytes || bytes>ART_LIMIT || cancel())return NULL;
    unsigned char *encoded=ext_alloc(bytes);
    if(!encoded)return NULL;
    size_t got=0;
    while(got<bytes && !cancel()){
        size_t n=bytes-got;if(n>4096)n=4096;
        if(fread(encoded+got,1,n,f)!=n)break;
        got+=n;
#ifdef ESP_PLATFORM
        if(!(got%65536))vTaskDelay(1);
#endif
    }
    if(got==bytes && bytes>3 && encoded[0]==255 && encoded[1]==216 && !cancel()){
        uint16_t *jpeg=jpeg_frame(encoded,bytes,cancel);
        if(jpeg){free(encoded);return jpeg;}
    }
    int w,h,ch;
    unsigned char *rgb=NULL;
    if(got==bytes && !cancel() && stbi_info_from_memory(encoded,bytes,&w,&h,&ch) &&
       w>0 && h>0 && (unsigned)w*h<=1600000)
        rgb=stbi_load_from_memory(encoded,bytes,&w,&h,&ch,3);
    free(encoded);
    if(!rgb)return NULL;
    uint16_t *frame=ext_alloc(410*502*sizeof(uint16_t));
    if(frame){
        int cw=w,chh=h;
        if(w*502>h*410)cw=(h*410+501)/502;else chh=(w*502+409)/410;
        for(int y=0;y<502;y++){
            if(!(y%32) && cancel()){free(frame);frame=NULL;break;}
            int row=((h-chh)/2+(2*y+1)*chh/1004)*w;
            for(int x=0;x<410;x++){
                int col=(w-cw)/2+(2*x+1)*cw/820;
                unsigned char *p=rgb+3*(row+col);
                frame[410*y+x]=(p[0]>>3)<<11 | (p[1]>>2)<<5 | p[2]>>3;
            }
        }
    }
    stbi_image_free(rgb);
    return frame;
}
static unsigned word(const unsigned char *p,bool sync){
    unsigned n=0;
    for(int i=0;i<4;i++){
        if(sync && p[i]>=128)return 0;
        n=(n<<(sync?7:8))|p[i];
    }
    return n;
}
static void text_frame(char out[128],const unsigned char *p,size_t n){
    if(n<2 || p[0]>3)return;
    unsigned enc=*p++,j=0;n--;
    bool le=enc==1;
    if((enc==1 || enc==2) && n>=2 && ((p[0]==255 && p[1]==254)||(p[0]==254 && p[1]==255))){
        le=p[0]==255;p+=2;n-=2;
    }
    while(n && j<124){
        unsigned cp;
        if(enc==3){
            size_t k=*p<128?1:*p<194?0:*p<224?2:*p<240?3:*p<245?4:0;
            if(!k || k>n || *p<32)break;
            for(size_t i=1;i<k;i++)if((p[i]&192)!=128){out[j]=0;return;}
            memcpy(out+j,p,k);p+=k;n-=k;j+=k;continue;
        }
        if(enc==0){cp=*p++;n--;}
        else{
            if(n<2)break;
            cp=le?p[0]+256*p[1]:256*p[0]+p[1];p+=2;n-=2;
            if(cp>=0xd800 && cp<=0xdfff)cp='?';
        }
        if(cp<32)break;
        if(cp<128)out[j++]=cp;
        else{
            if(cp>=2048){out[j++]=224|(cp>>12);out[j++]=128|((cp>>6)&63);}
            else out[j++]=192|(cp>>6);
            out[j++]=128|(cp&63);
        }
    }
    out[j]=0;
}
typedef struct {long offset;unsigned size;} photo;
static void id3(FILE *f,music_cover *art,bool (*cancel)(void)){
    unsigned char b[1024];
    if(fread(b,1,10,f)!=10 || memcmp(b,"ID3",3) || (b[3]!=3 && b[3]!=4) || (b[5]&128))return;
    unsigned end=10+word(b+6,true);
    if(end>TAG_LIMIT)return;
    bool v4=b[3]==4;
    unsigned pos=10;
    if(b[5]&64){
        if(fread(b,1,4,f)!=4)return;
        unsigned extra=word(b,v4);if(extra>TAG_LIMIT)return;
        pos+=extra+(v4?0:4);
    }
    photo pics[2]={{0}};
    for(int i=0;i<256 && pos+10<=end && !cancel();i++){
        if(fseek(f,pos,SEEK_SET) || fread(b,1,10,f)!=10 || !b[0])break;
        unsigned size=word(b+4,v4);pos+=10;
        if(!size || size>end-pos)break;
        pos+=size;
        if(b[9])continue;
        bool title=!memcmp(b,"TIT2",4),artist=!memcmp(b,"TPE1",4),pic=!memcmp(b,"APIC",4);
        if(!pic && !title && !artist)continue;
        unsigned take=size>sizeof b?sizeof b:size;
        if(fread(b,1,take,f)!=take)break;
        if(title || artist){text_frame(title?art->title:art->artist,b,take);continue;}
        unsigned off=1;
        while(off<take && b[off])off++;
        if(off+2>=take)continue;
        unsigned slot=b[off+1]==3?0:1;
        off+=2;
        unsigned step=(b[0]==1 || b[0]==2)?2:1;
        while(off+step<=take && (b[off] || b[off+step-1]))off+=step;
        if(off+step>take)continue;
        off+=step;
        if(off<size && size-off<=ART_LIMIT && !pics[slot].size)
            pics[slot]=(photo){pos-size+off,size-off};
    }
    for(int i=0;i<2 && !art->pixels;i++)
        if(pics[i].size && !fseek(f,pics[i].offset,SEEK_SET))
            art->pixels=decode_picture(f,pics[i].size,cancel);
}
music_cover *cover_read(const char *track,FILE *(*open_file)(const char *),bool (*cancel)(void)){
    music_cover *art=calloc(1,sizeof(*art));
    if(!art)return NULL;
    const char *ext=strrchr(track,'.'),*base=strrchr(track,'/');
    if(!ext || !base)return art;
    if(!strcasecmp(ext,".mp3")){
        FILE *f=open_file(track);
        if(f){id3(f,art,cancel);fclose(f);}
    }
    const char *suffix[]={".jpg",".png",".jpeg","cover.jpg","folder.jpg","cover.png","folder.png"};
    for(unsigned i=0;i<sizeof suffix/sizeof *suffix && !art->pixels && !cancel();i++){
        char name[MUSIC_PATH];
        size_t head=(i<3?ext:base+1)-track;
        if(head+strlen(suffix[i])>=sizeof name)continue;
        memcpy(name,track,head);strcpy(name+head,suffix[i]);
        FILE *f=open_file(name);
        if(!f)continue;
        if(!fseek(f,0,SEEK_END)){
            long size=ftell(f);
            if(size>0 && !fseek(f,0,SEEK_SET))art->pixels=decode_picture(f,size,cancel);
        }
        fclose(f);
    }
    return art;
}
void cover_free(music_cover *art){
    if(art){free(art->pixels);free(art);}
}
