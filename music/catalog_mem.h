#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#endif
// Catalog/playlist buffers are not DMA data. Keep small and large strings
// out of scarce internal SRAM even when below SPIRAM_MALLOC_ALWAYSINTERNAL.
static inline void *catalog_calloc(size_t n,size_t size){
    if(!n || !size || n>SIZE_MAX/size)return NULL;
#ifdef ESP_PLATFORM
    return heap_caps_calloc(n,size,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
#else
    return calloc(n,size);
#endif
}
static inline char *catalog_dup(const char *s){
    size_t len=strlen(s)+1;
    char *p=catalog_calloc(len,1);
    if(p)memcpy(p,s,len);
    return p;
}
