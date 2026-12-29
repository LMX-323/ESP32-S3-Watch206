// Compile the firmware's handler against a small deterministic transport.
#include <assert.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include "transfer.h"
#include "storage.h"
#define ESP_OK 0
#define ESP_FAIL -1
#define AF_INET 2
#define CONFIG_LWIP_IPV6 1
#define AF_INET6 10
static int mapped_peer;
struct sockaddr_in6 {int sin6_family;struct {unsigned char s6_addr[16];} sin6_addr;};
#define HTTP_GET 1
#define BSP_SD_MOUNT_POINT "card"
typedef struct {
    const char *uri,*host,*origin,*op,*key;
    int method,code;
    unsigned content_len;
    char body[96];
} httpd_req_t;
typedef int esp_err_t,httpd_handle_t;
typedef unsigned socklen_t;
struct sockaddr_in {int sin_family;struct {unsigned s_addr;} sin_addr;};
struct sockaddr;
static unsigned now=1,ip=0xc0a80102;
static int64_t esp_timer_get_time(void){return 1000LL*now;}
static unsigned esp_random(void){static unsigned i=15;return ++i;}
static int getpeername(int s,struct sockaddr *a,socklen_t *l){
    if(mapped_peer){
        struct sockaddr_in6 *v6=(void*)a;assert(*l>=sizeof *v6);*l=sizeof *v6;
        v6->sin6_family=AF_INET6;
        if(mapped_peer==1)v6->sin6_addr.s6_addr[10]=v6->sin6_addr.s6_addr[11]=255;
        memcpy(v6->sin6_addr.s6_addr+12,&ip,4);return 0;
    }
    *l=sizeof(struct sockaddr_in);
    struct sockaddr_in *p=(void*)a;p->sin_family=AF_INET;p->sin_addr.s_addr=ip;return 0;
}
#define httpd_req_to_sockfd(r) 0
#define httpd_req_get_hdr_value_len(r,h) strlen((r)->origin)
static int httpd_req_get_hdr_value_str(httpd_req_t *r,const char *key,char *out,size_t n){
    const char *s=!strcmp(key,"Host")?r->host:!strcmp(key,"Origin")?r->origin:
        !strcmp(key,"X-Key")?r->key:!strcmp(key,"X-Op")?r->op:!strcmp(key,"X-Path")?"/a.mp3":NULL;
    if(!s||strlen(s)>=n)return ESP_FAIL;
    strcpy(out,s);return 0;
}
#define httpd_resp_set_status(r,s) ((r)->code=atoi(s))
#define httpd_resp_set_hdr(r,k,v) ((void)0)
#define httpd_resp_set_type(r,v) ((void)0)
#define httpd_resp_send(r,v,n) 0
#define httpd_resp_send_chunk(r,v,n) 0
#define httpd_resp_sendstr(r,v) (strcpy((r)->body,v),0)
#define httpd_req_recv(r,d,n) -1
#define esp_vfs_fat_info(p,t,f) (*(t)=9,*(f)=8,0)
bool wf_decode(char *s,const char *p){strcpy(s,p);return true;}
int wf_run(const char *root,wf_request *r){return 200;}
#include "auth-test.inc"
static int test(httpd_req_t *r){
    r->code=200;
    int ret=handler(r);assert((ret==0)==(r->code==200));return r->code;
}
int main(void){
    strcpy(session.host,"192.168.1.1:8080");strcpy(session.pin,"00123456");
    session.addr=0xc0a80101;session.mask=0xffffff00;
    httpd_req_t r={.uri="/api",.host="192.168.1.1:8080",.origin="http://192.168.1.1:8080",.op="list",.key=""};
    assert(test(&r)==403);
    r.key="00123456";r.op="login";
    r.host="other";assert(test(&r)==403);r.host=session.host;
    r.origin="http://other";assert(test(&r)==403);r.origin="";
    ip=0x0a000001;assert(test(&r)==403);ip=0xc0a80102;
    r.key="00000000";for(int i=0;i<5;i++)assert(test(&r)==403);
    r.key="00123456";assert(test(&r)==429);
    now+=31000;assert(test(&r)==200&&strlen(r.body)==32);
    char token[40];strcpy(token,r.body);r.key=token;r.op="list";
    mapped_peer=2;assert(test(&r)==403);
    mapped_peer=1;assert(test(&r)==200);
    ip++;assert(test(&r)==403);ip--;assert(test(&r)==200);
    r.op="ticket";assert(test(&r)==200);
    char url[64];snprintf(url,sizeof url,"/download?%.32s",r.body);
    r.method=HTTP_GET;r.uri=url;assert(test(&r)==200);assert(test(&r)==403);
    r.method=0;r.uri="/api";r.op="login";r.key=session.pin;assert(test(&r)==200);
    r.op="list";r.key=token;assert(test(&r)==403);
    r.key=session.token;assert(test(&r)==200);
    now+=300001;assert(wf_expired()&&test(&r)==403);
    puts("PASS firmware HTTP handler mock: IPv4 and mapped IPv4, host/origin, subnet, pin cooldown, session, single-use download, expiry");
}
