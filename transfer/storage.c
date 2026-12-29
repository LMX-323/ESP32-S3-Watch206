#include "storage.h"
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <stdio.h>
#include <sys/stat.h>
#include <dirent.h>
#include <errno.h>
#include <unistd.h>
#ifdef ESP_PLATFORM
#include "esp_rom_crc.h"
#define checksum esp_rom_crc32_le
#else
#include <direct.h>
#define mkdir(p,mode) _mkdir(p)
static uint32_t checksum(uint32_t c,const unsigned char *p,unsigned n){
    c=~c;
    while(n--){c^=*p++;for(unsigned i=0;i<8;i++)c=(c>>1)^((c&1)?0xedb88320U:0U);}
    return ~c;
}
#endif
static int digit(unsigned c){
    if(c>='0' && c<='9')return c-'0';
    c|=32;
    return c>='a' && c<='f'?(int)c-'a'+10:-1;
}
// Decode once. Reject non-canonical UTF-8, FAT aliases and hidden work files.
bool wf_decode(char *out,const char *s){
    unsigned n=0;
    while(*s){
        unsigned c=(unsigned char)*s++;
        if(c=='%'){
            int a=digit(*s++);if(a<0)return false;
            int b=digit(*s++);if(b<0)return false;
            c=(a<<4)|b;
        }
        if(n>=WF_PATH-1 || c<32 || c==127 || strchr("\\:*?\"<>|~",c))return false;
        out[n++]=c;
    }
    out[n]=0;
    const unsigned char *p=(unsigned char*)out;
    if(*p++!='/')return false;
    while(*p){
        if(*p=='.'||*p==' '||*p=='/'||!strncasecmp((const char*)p,"System Volume Information",25))return false;
        while(*p && *p!='/'){
            unsigned c=*p++;
            if(c<128)continue;
            if(c<194||c>244||(c==224 && *p<160)||(c==237 && *p>=160)||
               (c==240 && *p<144)||(c==244 && *p>=144))return false;
            for(int k=c<224?1:c<240?2:3;k;k--)if((*p++&192)!=128)return false;
        }
        if(p[-1]=='.'||p[-1]==' ')return false;
        if(*p && !*++p)return false;
    }
    return true;
}
static int kind(const char *name,uint32_t *size){
    struct stat s;
    if(stat(name,&s))return errno==ENOENT?0:-1;
    if(size)*size=(uint32_t)s.st_size;
    return S_ISDIR(s.st_mode)?2:1;
}
static int list_dir(wf_request *r,const char *name){
    DIR *d=opendir(name);
    if(!d)return 404;
    int result=200;
    size_t used=0;
    for(;;){
        errno=0;
        struct dirent *e=readdir(d);
        if(!e){if(errno)result=500;break;}
        const char *s=e->d_name;
        if(*s=='.'||strchr(s,'~')||!strcasecmp(s,"System Volume Information"))continue;
        char full[WF_PATH];
        if(snprintf(full,sizeof full,"%s%s%s",name,name[strlen(name)-1]=='/'?"":"/",s)>=(int)sizeof full)continue;
        uint32_t size=0;
        int type=kind(full,&size);
        if(type<1)continue;
        if(used+strlen(s)+24>=WF_BUFFER){
            if(!r->send(r->ctx,r->buf,used)){result=500;break;}
            used=0;
        }
        used+=snprintf((char*)r->buf+used,WF_BUFFER-used,"%c%lu:%s\n",type==2?'D':'F',(unsigned long)size,s);
    }
    closedir(d);
    if(result==200 && used && !r->send(r->ctx,r->buf,used))return 500;
    return result;
}
static int append(wf_request *r,const char *temp){
    if(!r->bytes || r->bytes>WF_CHUNK || r->offset>r->total || r->bytes>r->total-r->offset)return 400;
    uint32_t size=0;
    if(r->offset && (kind(temp,&size)!=1 || size!=r->offset))return 409;
    FILE *f=fopen(temp,r->offset?"ab":"wb");
    if(!f)return 507;
    setvbuf(f,NULL,_IONBF,0);
    int result=200;
    for(unsigned pos=0;pos<r->bytes;){
        unsigned len=r->bytes-pos;
        if(len>WF_BUFFER)len=WF_BUFFER;
        unsigned got=0;
        while(got<len){
            int n=r->read(r->ctx,r->buf+got,len-got);
            if(n<=0){result=408;break;}
            got+=n;
        }
        if(result!=200)break;
        if(fwrite(r->buf,1,len,f)!=len){result=507;break;}
        pos+=len;
        if(!r->progress(r->offset+pos,r->total,1)){result=408;break;}
    }
    if(fclose(f))result=507;
    return result;
}
static int stream(wf_request *r,const char *path,uint32_t size,bool verify){
    FILE *f=fopen(path,"rb");
    if(!f)return 404;
    setvbuf(f,NULL,_IONBF,0);
    uint32_t crc=0,done=0;
    int result=200;
    while(done<size){
        unsigned n=size-done>WF_BUFFER?WF_BUFFER:size-done;
        if(fread(r->buf,1,n,f)!=n){result=500;break;}
        if(verify)crc=checksum(crc,r->buf,n);
        else if(!r->send(r->ctx,r->buf,n)){result=500;break;}
        done+=n;
        if(!r->progress(done,size,verify?2:3)){result=408;break;}
    }
    if(fclose(f))result=500;
    return result==200 && verify && crc!=r->crc?422:result;
}
static bool work_name(char *dst,const char *path,const char *prefix){
    const char *base=strrchr(path,'/')+1;
    return snprintf(dst,WF_PATH,"%.*s%s%s",(int)(base-path),path,prefix,base)<WF_PATH;
}
int wf_run(const char *root,wf_request *r){
    char src[WF_PATH],dst[WF_PATH],path[WF_PATH],part[WF_PATH],bak[WF_PATH];
    if(!wf_decode(path,r->path)||snprintf(src,sizeof src,"%s%s",root,path)>=(int)sizeof src)return 400;
    const char *op=r->op;
    if(strcmp(op,"put") && r->bytes)return 400;
    if(!strcmp(op,"list"))return list_dir(r,src);
    if(!strcmp(path,"/"))return 400;
    uint32_t size=0;
    int type=kind(src,&size);
    if(type<0)return 500;
    if(!strcmp(op,"get"))return type==1?stream(r,src,size,false):404;
    if(!strcmp(op,"mkdir"))return type?409:mkdir(src,0775)?500:200;
    if(!strcmp(op,"delete"))return !type?404:(type==2?rmdir(src):remove(src))?409:200;
    if(!strcmp(op,"move")){
        if(!type)return 404;
        if(!wf_decode(path,r->to)||!strcmp(path,"/")||snprintf(dst,sizeof dst,"%s%s",root,path)>=(int)sizeof dst)return 400;
        if(kind(dst,NULL) || (!strncasecmp(src,dst,strlen(src)) && dst[strlen(src)]=='/'))return 409;
        return rename(src,dst)?500:200;
    }
    if(!work_name(part,src,".wf-part-")||!work_name(bak,src,".wf-bak-")||r->total>0x7fffffff)return 400;
    int backup=kind(bak,NULL);
    if(backup<0)return 500;
    // Recover a power loss between renames. Never overwrite either copy on ambiguity.
    if(backup && !type){
        if(rename(bak,src))return 500;
        type=1;
    }
    if(!strcmp(op,"stat")){
        size=0;
        int staged=kind(part,&size);
        if(staged<0)return 500;
        char msg[60];int n=snprintf(msg,sizeof msg,"%d %lu",type,(unsigned long)size);
        return r->send(r->ctx,msg,n)?200:500;
    }
    if(!strcmp(op,"discard"))return kind(part,NULL)==0||!remove(part)?200:500;
    if(type==2 || (type && !r->replace))return 409;
    if(!strcmp(op,"put"))return append(r,part);
    if(strcmp(op,"finish"))return 400;
    if(!r->total){
        FILE *f=fopen(part,"wb");
        if(!f || fclose(f))return 507;
    }
    if(kind(part,&size)!=1 || size!=r->total)return 409;
    int code=stream(r,part,size,true);
    if(code!=200)return code;
    if(!r->progress(size,size,2))return 408;
    if(type && (kind(bak,NULL)!=0 || rename(src,bak)))return 409;
    if(rename(part,src)){
        if(type)rename(bak,src);
        return 500;
    }
    if(type && remove(bak))return 500;
    return 200;
}
