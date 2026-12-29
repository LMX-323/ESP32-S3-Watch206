// A request runs on one HTTP worker. Only that worker may access the leased volume.
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#define WF_CHUNK (512*1024)
#define WF_BUFFER 16384
#define WF_PATH 256
typedef struct {
    const char *op,*path,*to;
    uint32_t offset,total,crc,bytes;
    bool replace;
    void *ctx;
    unsigned char *buf;
    int (*read)(void *,void *,size_t);
    bool (*send)(void *,const void *,size_t);
    bool (*progress)(uint32_t,uint32_t,unsigned);
} wf_request;
int wf_run(const char *root,wf_request *r);
bool wf_decode(char *out,const char *encoded);
