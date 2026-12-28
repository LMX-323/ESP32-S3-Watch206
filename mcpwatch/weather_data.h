#pragma once
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include "cJSON.h"

typedef struct { int sky, celsius; } weather_reading;

// wttr.in j2 returns signed decimal strings. Do not turn missing fields into 0°C.
static bool weather_number(const cJSON *item,int *value){
    if(!cJSON_IsString(item) || !item->valuestring)return false;
    const char *s=item->valuestring;
    const char *digits=s+(*s=='-' || *s=='+');
    size_t n=strlen(digits);
    if(!n || n>3 || strspn(digits,"0123456789")!=n)return false;
    *value=(int)strtol(s,NULL,10);
    return true;
}

static bool weather_parse(const char *body,size_t size,weather_reading *out){
    // Require the complete NUL-terminated document, including for chunked transfers.
    if(!size || body[size] || memchr(body,0,size))return false;
    cJSON *root=cJSON_ParseWithLengthOpts(body,size+1,NULL,true);
    if(!root)return false;
    const cJSON *entries=cJSON_GetObjectItemCaseSensitive(root,"current_condition");
    const cJSON *entry=cJSON_IsArray(entries)?cJSON_GetArrayItem(entries,0):NULL;
    int temp,code;
    bool valid=cJSON_IsObject(entry) &&
        weather_number(cJSON_GetObjectItemCaseSensitive(entry,"temp_C"),&temp) &&
        temp>=-90 && temp<=60 &&
        weather_number(cJSON_GetObjectItemCaseSensitive(entry,"weatherCode"),&code) &&
        code>=113 && code<=395;
    if(valid){
        // Map WWO conditions to Mono's three glyphs. Fog uses cloud, snow uses precipitation.
        int sky=code==113?1:(code<176 || code==248 || code==260)?2:3;
        *out=(weather_reading){sky,temp};
    }
    cJSON_Delete(root);
    return valid;
}
