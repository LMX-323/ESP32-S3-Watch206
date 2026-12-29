// Test-only adapter. Run inside a new temporary directory containing "card".
#include "../transfer/storage.h"
#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <io.h>
#include <string.h>
#include <windows.h>
static int receive(void *ctx,void *buf,size_t n){return fread(buf,1,n,stdin);}
static bool send_data(void *ctx,const void *buf,size_t n){return fwrite(buf,1,n,stdout)==n;}
static bool step(uint32_t p,uint32_t total,unsigned op){return true;}
int main(int argc,char **argv){
    static unsigned char buf[WF_BUFFER];
    if(argc!=9 || GetACP()!=CP_UTF8)return 20;
    _setmode(_fileno(stdin),_O_BINARY);_setmode(_fileno(stdout),_O_BINARY);
    wf_request r={.op=argv[1],.path=argv[2],.to=argv[3],.bytes=atoi(argv[4]),
        .offset=atoi(argv[5]),.total=atoi(argv[6]),.crc=strtoul(argv[7],NULL,10),
        .replace=atoi(argv[8]),.buf=buf,.read=receive,.send=send_data,.progress=step};
    int code=wf_run("card",&r);
    fprintf(stderr,"%d",code);
    return 0;
}
