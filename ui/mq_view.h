#pragma once
#include <stdint.h>
#include <stdbool.h>
enum { MQ_OFF, MQ_BLE, MQ_WIFI };
enum { MQ_DISABLED, MQ_SCAN, MQ_WAIT, MQ_SUB, MQ_NOIP, MQ_CONNECT, MQ_ONLINE, MQ_NO_CFG, MQ_CLOCK, MQ_RETRY };
enum { MQ_AUTO, MQ_WEATHER, MQ_CODEX, MQ_MESSAGE };
enum { MQ_NONE, MQ_NOTIFY, MQ_TEXT, MQ_CHOICE, MQ_SLEEP };
enum { MQ_MAX=512, MQ_REPLY=48 };
typedef struct {
    unsigned token;
    int kind,count;
    char message[MQ_MAX+1],buttons[4][25];
} mq_prompt;
typedef struct {
    int mode,phase,mtu,code,pct;
    unsigned received,dropped,sent;
    mq_prompt prompt;
} mq_view;
typedef struct {
    bool change,scan;
    int mode,index;
    unsigned token;
    char text[MQ_REPLY+1];
} mq_command;
void mq_weather(int condition,int celsius,bool valid);
void mq_codex(int code,int pct);
