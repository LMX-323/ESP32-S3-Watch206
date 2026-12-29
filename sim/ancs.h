#pragma once
#include "notices.h"

static uint32_t demo_uid;
static uint64_t demo_seq;
static bool ancs_key(unsigned key){
    if(key=='Z'){notice_lock(!notice_locked());return true;}
    if(!phone_session())return false;
    phone_event e={.session=phone_session(),.category=4,.category_count=1,.action=PHONE_ADD};
    char title[80];
    switch(key){
    case 'E': // WeChat: active by default
    case 'N': // generic message: quiet by default
        e.uid=++demo_uid;
        e.sender="林晓";e.source=key=='E'?"微信":"消息";
        e.app=key=='E'?"com.tencent.xin":"com.apple.MobileSMS";e.title="晚上一起去散步吗？";
        e.body="七点在公园门口见，\n沿湖走一圈吧。";
        break;
    case 'Y':
        e.uid=++demo_uid;e.group=1;
        snprintf(title,sizeof title,"模拟长文 / 第 %u 条",e.uid);
        e.title=title;
        e.body="今天的活动目标已完成。晚上一起去散步吗？七点在公园门口见，沿湖走一圈吧。\n\n"
               "今天 14:00 - 14:30 项目例会，线上会议室。\n\n"
               "时间改到晚上八点。起身活动一下吧。\n\n"
               "打开 Codex 查看任务状态。";
        break;
    case 'H':e.uid=++demo_uid;e.category=0;e.title="模拟";break;
    case 'U':case 'D':
        for(unsigned i=0;i<system_count();i++){
            const notice *n=notice_at(i);
            if(n->kind!=NOTICE_PHONE)continue;
            e.uid=n->uid;
            e.action=key=='U'?PHONE_MODIFY:PHONE_REMOVE;
            e.title="模拟消息已更新";e.body="时间改到晚上八点。";
            break;
        }
        if(e.action==PHONE_ADD)return false;
        break;
    default:return false;
    }
    e.sequence=++demo_seq;
    return phone_receive(&e);
}
void system_demo_notice(void){ancs_key('N');}
