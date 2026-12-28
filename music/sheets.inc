// Included by player.c. Index only paths already in the scanned catalog.
// M3U8 strings are never opened as file names. Keep missing entries for round trips.
#include <sys/stat.h>
#define PLDIR ROOT_DIR "/Playlists"
typedef struct {
    music_sheet data;
    char **missing;
    char suffix[7];
    bool recover;
} sheet_record;
static sheet_record *books;
static void free_record(sheet_record *r){
    if(!r->missing)return;
    for(unsigned i=0;i<MUSIC_CAP;i++)free(r->missing[i]);
    free(r->missing);r->missing=NULL;
}
static void clear_sheets(void){
    if(books)for(unsigned i=0;i<MUSIC_LISTS;i++)free_record(&books[i]);
    free(books);books=NULL;
}
#if defined(ESP_PLATFORM) || defined(WATCH206_HOST_POSIX)
#define pl_open fopen
#define pl_unlink remove
#define pl_move rename
static bool pl_dir(void){
    struct stat s;
    if(!stat(PLDIR,&s))return S_ISDIR(s.st_mode);
    return mkdir(PLDIR,0775)==0;
}
static bool pl_exists(const char *p){struct stat s;return !stat(p,&s);}
#ifdef WATCH206_HOST_POSIX
static int fault;
void music_demo_write_fault(int stage){fault=stage;}
#endif
#else
static bool wide_path(const char *s,wchar_t *p){
    return MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s,-1,p,MUSIC_PATH)!=0;
}
static bool pl_dir(void){
    DWORD flags=GetFileAttributesA(PLDIR);
    if(flags==INVALID_FILE_ATTRIBUTES)return !!CreateDirectoryA(PLDIR,NULL);
    return (flags&FILE_ATTRIBUTE_DIRECTORY) && !(flags&FILE_ATTRIBUTE_REPARSE_POINT);
}
static bool pl_exists(const char *p){
    wchar_t name[MUSIC_PATH];return wide_path(p,name) && GetFileAttributesW(name)!=INVALID_FILE_ATTRIBUTES;
}
static FILE *pl_open(const char *p,const char *mode){
    wchar_t name[MUSIC_PATH];
    if(!wide_path(p,name))return NULL;
    DWORD flags=GetFileAttributesW(name);
    if(flags!=INVALID_FILE_ATTRIBUTES && (flags&FILE_ATTRIBUTE_REPARSE_POINT))return NULL;
    return _wfopen(name,*mode=='r'?L"rb":L"wb");
}
static int pl_unlink(const char *p){
    wchar_t name[MUSIC_PATH];return wide_path(p,name)?_wremove(name):-1;
}
static int pl_move(const char *a,const char *b){
    wchar_t src[MUSIC_PATH],dst[MUSIC_PATH];
    return wide_path(a,src) && wide_path(b,dst)?_wrename(src,dst):-1;
}
static int fault;
void music_demo_write_fault(int stage){fault=stage;}
#endif
static bool valid_name(const char *s){
    size_t n=strnlen(s,MUSIC_NAME);
    if(!n || n>=MUSIC_NAME || *s=='.' || *s==' ' || s[n-1]==' ' || s[n-1]=='.')return false;
    for(;*s;s++)if((unsigned char)*s<32 || strchr("/\\:*?\"<>|",*s))return false;
    return true;
}
static void find_sheet(const char *dir,const char *name){
    if(!finding || strcasecmp(dir,PLDIR) || !books)return;
    size_t n=strlen(name);
    bool bak=n>8 && !strcasecmp(name+n-8,".tf4-bak");
    if(bak)n-=8;
    if(n<=5 || n-5>=MUSIC_NAME || strncasecmp(name+n-5,".m3u8",5))return;
    char base[MUSIC_NAME];memcpy(base,name,n-5);base[n-5]=0;
    if(!valid_name(base))return;
    for(unsigned i=0;i<info.lists;i++){
        if(!strcasecmp(books[i].data.name,base)){
            if(!bak)books[i].recover=false;
            return;
        }
    }
    if(info.lists==MUSIC_LISTS){info.limited=true;return;}
    sheet_record *r=&books[info.lists++];
    strcpy(r->data.name,base);memcpy(r->suffix,name+n-5,5);r->recover=bak;
}
static void resolve_entry(sheet_record *r,char *line){
    music_sheet *s=&r->data;
    if(s->count>=MUSIC_CAP){s->readonly=true;return;}
    for(char *q=line;*q;q++)if(*q=='\\')*q='/';
    while(!strncmp(line,"./",2))line+=2;
    if(!strncmp(line,"../",3))line+=3;
    else if(*line=='/')line++;
    if(!*line || strstr(line,"../") || strchr(line,':') || strlen(line)>=MUSIC_PATH){
        s->readonly=true;return;
    }
    for(unsigned j=0;j<info.count;j++){
        if(!strcasecmp(paths[j]+sizeof(ROOT_DIR),line)){s->ids[s->count++]=j;return;}
    }
    if(!r->missing)r->missing=catalog_calloc(MUSIC_CAP,sizeof(char*));
    if(!r->missing || !(r->missing[s->count]=catalog_dup(line))){s->readonly=true;return;}
    s->ids[s->count]=MUSIC_CAP+s->count;s->count++;
}
static void read_sheets(void){
    for(unsigned i=0;i<info.lists;i++){
        sheet_record *r=&books[i];
        char p[MUSIC_PATH],tmp[MUSIC_PATH+12],line[MUSIC_PATH+12];
        snprintf(p,sizeof p,PLDIR "/%s%s",r->data.name,r->suffix);
        if(r->recover){
            snprintf(tmp,sizeof tmp,"%s.tf4-bak",p);
            if(!pl_exists(p) && pl_move(tmp,p))r->data.readonly=true;
        }
        FILE *f=pl_open(p,"rb");
        if(!f){r->data.readonly=true;continue;}
        unsigned lines=0;
        while(fgets(line,sizeof line,f)){
            if(++lines>1024 || (!strchr(line,'\n') && !feof(f))){r->data.readonly=true;break;}
            char *v=line;
            if(lines==1 && !strncmp(v,"\xef\xbb\xbf",3))v+=3;
            v[strcspn(v,"\r\n")]=0;
            if(*v && *v!='#')resolve_entry(r,v);
            if(r->data.readonly)break;
        }
        if(ferror(f))r->data.readonly=true;
        fclose(f);
    }
}
bool music_sheet_get(music_info t,unsigned id,music_sheet *out){
    guard();
    bool valid=published.generation==t.generation && published.revision==t.revision && id<published.lists;
    if(valid)*out=books[id].data;
    unguard();return valid;
}
bool music_missing_path(music_info t,unsigned id,unsigned key,char *dst){
    guard();
    bool valid=published.generation==t.generation && published.revision==t.revision &&
        id<published.lists && key>=MUSIC_CAP && key<2*MUSIC_CAP &&
        books[id].missing && books[id].missing[key-MUSIC_CAP];
    if(valid)strcpy(dst,books[id].missing[key-MUSIC_CAP]);
    unguard();return valid;
}
bool music_choose(music_info t,unsigned id,unsigned row){
    if(id==MUSIC_ALL)return music_select(t.generation,row);
    return id<MUSIC_LISTS && row<MUSIC_CAP &&
        submit((command){MUSIC_FROM_LIST,((id+1)<<8)|row,t.generation,t.revision});
}
// One editor, one immutable transaction. The disk worker never modifies live queues.
typedef struct {
    music_sheet sheet;
    unsigned id,token;
    bool remove;
    int result;
} edit_request;
static edit_request change;
static atomic_bool reserved;
static bool saving;
static unsigned next_token;
unsigned music_save(music_info t,unsigned id,const music_sheet *draft,bool remove){
    if(!draft || id>MUSIC_ALL || draft->count>MUSIC_CAP || !valid_name(draft->name) ||
       atomic_exchange(&reserved,true))return 0;
    unsigned ticket=++next_token;
    change=(edit_request){.id=id,.token=ticket,.sheet=*draft,.remove=remove};
    if(submit((command){MUSIC_SAVE,t.revision,t.generation,ticket}))return ticket;
    atomic_store(&reserved,false);return 0;
}
static void start_save(command c){
    if(!mounted || !books || c.generation!=info.generation || c.index!=info.revision ||
       (change.id!=MUSIC_ALL && change.id>=info.lists) ||
       (change.id==MUSIC_ALL && (change.remove || info.lists>=MUSIC_LISTS))){
        info.result=-1;info.receipt=c.serial;atomic_store(&reserved,false);return;
    }
    saving=true;
}
static int write_sheet(void){
    unsigned id=change.id;
    const music_sheet *s=&change.sheet;
    sheet_record *old=id<MUSIC_ALL?&books[id]:NULL;
    char target[MUSIC_PATH],prev[MUSIC_PATH],tmp[MUSIC_PATH+12],bak[MUSIC_PATH+12];
    if(!pl_dir())return -1;
    if(old)snprintf(prev,sizeof prev,PLDIR "/%s%s",old->data.name,old->suffix);
    if(change.remove)return old && !pl_unlink(prev)?1:-1;
    if(old && old->data.readonly)return -3;
    bool same=old && !strcmp(old->data.name,s->name);
    if(same)strcpy(target,prev);
    else snprintf(target,sizeof target,PLDIR "/%s.m3u8",s->name);
    if(!same && pl_exists(target))return -2;
#ifndef ESP_PLATFORM
    if(fault==3)return -1;
#endif
    if(old && !pl_exists(prev))return -1;
    if(old && !same && s->count==old->data.count && !memcmp(old->data.ids,s->ids,s->count))
        return pl_move(prev,target)?-1:1;
    snprintf(tmp,sizeof tmp,"%s.tf4-tmp",target);
    snprintf(bak,sizeof bak,"%s.tf4-bak",old?prev:target);
    if(pl_exists(bak))return -1;
    for(unsigned i=0;pl_exists(tmp);i++){
        if(i==9)return -1;
        snprintf(tmp,sizeof tmp,"%s.tf4-tmp%u",target,i);
    }
    FILE *f=pl_open(tmp,"wb");if(!f)return -1;
    bool ok=fputs("#EXTM3U\n",f)>=0;
    for(unsigned i=0;ok && i<s->count;i++){
        unsigned key=s->ids[i];
        const char *path=key<info.count?paths[key]+sizeof(ROOT_DIR):
            (key>=MUSIC_CAP && old && old->missing?old->missing[key-MUSIC_CAP]:NULL);
        ok=path && fprintf(f,"../%s\n",path)>0;
    }
    if(fflush(f) || ferror(f))ok=false;
    if(fclose(f))ok=false;
#ifndef ESP_PLATFORM
    if(fault==1)ok=false;
#endif
    if(!ok || (old && pl_move(prev,bak))){pl_unlink(tmp);return -1;}
#ifndef ESP_PLATFORM
    if(fault==2)return -1; // power cut between the two renames
#endif
    if(pl_move(tmp,target)){
        if(old)pl_move(bak,prev);
        pl_unlink(tmp);return -1;
    }
    if(old)pl_unlink(bak);
    return 1;
}
static void apply_change(void){
    sheet_record deleted={0};
    unsigned id=change.id;
    guard();
    if(change.result==1){
        if(change.remove){
            deleted=books[id];
            info.lists--;
            memmove(&books[id],&books[id+1],(info.lists-id)*sizeof(*books));
            memset(&books[info.lists],0,sizeof(*books));
            if(info.source==id){info.source=MUSIC_ALL;info.cursor=info.index;}
            else if(info.source<MUSIC_ALL && info.source>id)info.source--;
        }else{
            if(id==MUSIC_ALL)id=info.lists++;
            if(strcmp(books[id].data.name,change.sheet.name))strcpy(books[id].suffix,".m3u8");
            books[id].data=change.sheet;
            if(info.source==id){
                unsigned i=0;
                while(i<change.sheet.count && change.sheet.ids[i]!=info.index)i++;
                if(i<change.sheet.count)info.cursor=i;
                else if(change.sheet.count)info.cursor=UINT_MAX;
                else{info.source=MUSIC_ALL;info.cursor=info.index;}
            }
        }
        info.revision++;
    }
    info.result=change.result;info.receipt=change.token;
    published=info;
    unguard();
    free_record(&deleted);saving=false;atomic_store(&reserved,false);
}
