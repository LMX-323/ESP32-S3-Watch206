#include "transfer.h"
#include "storage.h"
#include "bsp/esp-bsp.h"
#include "esp_http_server.h"
#include "esp_vfs_fat.h"
#include "esp_timer.h"
#include "esp_random.h"
#include "esp_heap_caps.h"
#include "lwip/sockets.h"
#include <stdatomic.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <ctype.h>

extern const uint8_t page_start[] asm("_binary_index_html_start");
extern const uint8_t page_end[] asm("_binary_index_html_end");
static httpd_handle_t server;
static struct {
    char host[24],pin[9],token[33],ticket[33],download[3*WF_PATH+1];
    uint32_t addr,mask,client,retry,issued;
    unsigned fails;
    unsigned char *buffer;
} session;
static atomic_uint touched,meter;
static atomic_bool closing;
static unsigned ticks_ms(void){return (unsigned)(esp_timer_get_time()/1000);}
static bool progress(uint32_t at,uint32_t total,unsigned act){
    atomic_store(&touched,ticks_ms());
    atomic_store(&meter,act*128+(total?100ULL*at/total:0));
    return !atomic_load(&closing);
}
bool wf_expired(void){return ticks_ms()-atomic_load(&touched)>300000;}
void wf_progress(wf_state *s){
    unsigned m=atomic_load(&meter);
    s->activity=m/128;s->percent=m%128;
}
static void random_token(char *dst){
    for(int i=0;i<4;i++)snprintf(dst+8*i,9,"%08lx",(unsigned long)esp_random());
}
static bool header(httpd_req_t *r,const char *key,char *out,size_t n){
    *out=0;
    return httpd_req_get_hdr_value_str(r,key,out,n)==ESP_OK;
}
static bool number(httpd_req_t *r,const char *key,uint32_t *out){
    char s[12];
    if(!header(r,key,s,sizeof s)||!*s||strspn(s,"0123456789")!=strlen(s))return false;
    unsigned long long value=strtoull(s,NULL,10);
    if(value>UINT32_MAX)return false;
    *out=(uint32_t)value;return true;
}
static esp_err_t reject(httpd_req_t *r,int code){
    const char *status= code==400?"400 Bad Request":code==403?"403 Forbidden":
        code==404?"404 Not Found":code==408?"408 Timeout":code==409?"409 Conflict":
        code==422?"422 Checksum":code==429?"429 Too Many Requests":
        code==507?"507 Insufficient Storage":"500 I/O Error";
    httpd_resp_set_status(r,status);
    httpd_resp_set_hdr(r,"Connection","close");
    httpd_resp_sendstr(r,status);
    return ESP_FAIL;
}
typedef struct {httpd_req_t *req;bool started;} channel;
static int receive(void *ctx,void *dest,size_t n){
    return atomic_load(&closing)?-1:httpd_req_recv(((channel*)ctx)->req,dest,n);
}
static bool transmit(void *ctx,const void *src,size_t n){
    channel *ch=ctx;ch->started=true;
    return !atomic_load(&closing) && httpd_resp_send_chunk(ch->req,src,n)==ESP_OK;
}
// HTTPD uses a dual-stack socket with CONFIG_LWIP_IPV6. Admit only IPv4
// peers, including ::ffff:a.b.c.d, and compare both forms in network order.
static bool client_ip(httpd_req_t *r,uint32_t *ip){
    union {
        struct sockaddr_in v4;
#if CONFIG_LWIP_IPV6
        struct sockaddr_in6 v6;
#endif
    } peer={0};
    socklen_t len=sizeof peer;
    if(getpeername(httpd_req_to_sockfd(r),(struct sockaddr*)&peer,&len))return false;
    if(peer.v4.sin_family==AF_INET && len>=sizeof peer.v4){
        *ip=peer.v4.sin_addr.s_addr;
        return true;
    }
#if CONFIG_LWIP_IPV6
    const unsigned char mapped[12]={0,0,0,0,0,0,0,0,0,0,255,255};
    if(peer.v6.sin6_family==AF_INET6 && len>=sizeof peer.v6 &&
       !memcmp(peer.v6.sin6_addr.s6_addr,mapped,sizeof mapped)){
        memcpy(ip,peer.v6.sin6_addr.s6_addr+12,4);
        return true;
    }
#endif
    return false;
}
static esp_err_t handler(httpd_req_t *r){
    uint32_t ip;
    char host[32],origin[64],expected[40];
    snprintf(expected,sizeof expected,"http://%s",session.host);
    if(atomic_load(&closing)||wf_expired()||!client_ip(r,&ip)||
       ((ip^session.addr)&session.mask)||
       !header(r,"Host",host,sizeof host)||strcmp(host,session.host)||
       (httpd_req_get_hdr_value_len(r,"Origin") &&
       (!header(r,"Origin",origin,sizeof origin)||strcmp(expected,origin))))return reject(r,403);
    httpd_resp_set_hdr(r,"Cache-Control","no-store");
    httpd_resp_set_hdr(r,"X-Content-Type-Options","nosniff");
    httpd_resp_set_hdr(r,"Referrer-Policy","no-referrer");
    httpd_resp_set_hdr(r,"Content-Security-Policy","default-src 'none'; style-src 'unsafe-inline'; script-src 'unsafe-inline'; connect-src 'self'; frame-ancestors 'none'; base-uri 'none'");
    if(!strcmp(r->uri,"/")){
        httpd_resp_set_type(r,"text/html; charset=utf-8");
        return httpd_resp_send(r,(const char*)page_start,page_end-page_start);
    }
    char key[40],op[16],path[3*WF_PATH+1],to[3*WF_PATH+1]="",disposition[3*WF_PATH+60];
    channel ch={r,false};
    wf_request call={.op=op,.path=path,.to=to,.ctx=&ch,.buf=session.buffer,
        .progress=progress,.read=receive,.send=transmit};
    uint32_t now=ticks_ms();
    httpd_resp_set_type(r,"text/plain; charset=utf-8");
    if(r->method==HTTP_GET){
        if(!*session.ticket || session.client!=ip || now-session.issued>60000 ||
           strncmp(r->uri,"/download?",10)||strcmp(r->uri+10,session.ticket))return reject(r,403);
        *session.ticket=0;
        strcpy(path,session.download);strcpy(op,"get");
        // Only send the encoded basename, never untrusted raw header bytes.
        char decoded[WF_PATH];
        if(!wf_decode(decoded,path))return reject(r,400);
        const unsigned char *b=(unsigned char*)strrchr(decoded,'/')+1;
        int pos=snprintf(disposition,sizeof disposition,"attachment; filename*=UTF-8''");
        while(*b)pos+=snprintf(disposition+pos,sizeof disposition-pos,"%%%02X",*b++);
        httpd_resp_set_hdr(r,"Content-Disposition",disposition);
        httpd_resp_set_type(r,"application/octet-stream");
    }else{
        if(r->content_len>WF_CHUNK || !header(r,"X-Op",op,sizeof op) ||
           !header(r,"X-Key",key,sizeof key))return reject(r,400);
        if(!strcmp(op,"login")){
            if(session.fails>=5 && now-session.retry<30000)return reject(r,429);
            if(strcmp(key,session.pin)||r->content_len){
                session.fails++;session.retry=now;return reject(r,403);
            }
            session.fails=0;session.client=ip;*session.ticket=0;
            random_token(session.token);
            progress(0,0,0);
            return httpd_resp_sendstr(r,session.token);
        }
        if(!*session.token || ip!=session.client || strcmp(key,session.token))return reject(r,403);
        if(!header(r,"X-Path",path,sizeof path))return reject(r,400);
        call.bytes=r->content_len;
        if(!strcmp(op,"move") && !header(r,"X-To",to,sizeof to))return reject(r,400);
        if(!strcmp(op,"put") || !strcmp(op,"finish")){
            if(!number(r,"X-Size",&call.total)||!number(r,"X-At",&call.offset)||
               !number(r,"X-CRC",&call.crc))return reject(r,400);
            call.replace=header(r,"X-Replace",key,sizeof key)&&!strcmp(key,"1");
            if(!progress(call.offset,call.total,1))return reject(r,408);
        }else if(call.bytes)return reject(r,400);
        if(!strcmp(op,"ticket")){
            strcpy(session.download,path);random_token(session.ticket);
            session.issued=now;
            return httpd_resp_sendstr(r,session.ticket);
        }
        if(!strcmp(op,"space")){
            uint64_t total,free_space;char msg[56];
            if(esp_vfs_fat_info(BSP_SD_MOUNT_POINT,&total,&free_space)!=ESP_OK)return reject(r,500);
            snprintf(msg,sizeof msg,"%llu %llu",(unsigned long long)total,(unsigned long long)free_space);
            return httpd_resp_sendstr(r,msg);
        }
    }
    atomic_store(&touched,now);
    int code=wf_run(BSP_SD_MOUNT_POINT,&call);
    if(strcmp(op,"put")||code!=200)atomic_store(&meter,0);
    if(code!=200)return ch.started?ESP_FAIL:reject(r,code);
    return ch.started?httpd_resp_send_chunk(r,NULL,0):httpd_resp_sendstr(r,"");
}
bool wf_shutdown(void){
    atomic_store(&closing,true);
    if(server){
        if(httpd_stop(server)!=ESP_OK)return false;
        server=NULL;
    }
    free(session.buffer);
    memset(&session,0,sizeof session);
    return true;
}
bool wf_listen(const wf_state *s,uint32_t address,uint32_t mask){
    // Keep internal RAM for TCP, BLE and new task control blocks. DMA-capable
    // buffers avoid the SDMMC bounce copy on S3 when the memory budget permits.
    if(heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT)>56*1024)
        session.buffer=heap_caps_aligned_alloc(64,WF_BUFFER,MALLOC_CAP_INTERNAL|MALLOC_CAP_DMA);
    if(!session.buffer)session.buffer=heap_caps_aligned_alloc(64,WF_BUFFER,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if(!session.buffer)return false;
    session.addr=address;session.mask=mask;
    snprintf(session.host,sizeof session.host,"%s:8080",s->ip);
    strcpy(session.pin,s->pin);
    atomic_store(&closing,false);progress(0,0,0);
    httpd_config_t cfg=HTTPD_DEFAULT_CONFIG();
    cfg.server_port=8080;cfg.ctrl_port=32816;cfg.stack_size=20480;
    cfg.task_caps=MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT;
    cfg.max_open_sockets=3;cfg.lru_purge_enable=true;
    cfg.max_req_hdr_len=3072;cfg.recv_wait_timeout=5;cfg.send_wait_timeout=5;
    if(httpd_start(&server,&cfg)!=ESP_OK){server=NULL;wf_shutdown();return false;}
    const httpd_uri_t routes[]={
        {.uri="/",.method=HTTP_GET,.handler=handler},
        {.uri="/api",.method=HTTP_POST,.handler=handler},
        {.uri="/download",.method=HTTP_GET,.handler=handler}};
    for(unsigned i=0;i<3;i++)if(httpd_register_uri_handler(server,&routes[i])!=ESP_OK){wf_shutdown();return false;}
    return true;
}
