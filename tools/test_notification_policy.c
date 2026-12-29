#include <assert.h>
#include <stdio.h>
#include "notification_policy.h"
int main(void){
    notification_prefs p=NOTIFICATION_DEFAULT;
    assert(notification_valid(&p));
    assert(notification_class("com.tencent.xin",4)==NOTIFY_WECHAT);
    assert(notification_class("com.tencent.mqq",4)==NOTIFY_QQ);
    assert(notification_class("com.openai.chat",4)==NOTIFY_GPT);
    assert(notification_class("com.apple.mobilephone",1)==NOTIFY_PHONE);
    assert(notification_class("fake.com.tencent.xin",4)==NOTIFY_OTHER);
    assert(notification_class(NULL,0)==NOTIFY_OTHER);
    for(unsigned a=0;a<NOTIFY_GROUPS;a++){
        assert(notification_attention(p.mode[a],0,0)==(a==NOTIFY_WECHAT));
        assert(!notification_attention(p.mode[a],0,1));
        assert(!notification_attention(p.mode[a],0,4));
        assert(!notification_attention(p.mode[a],1,0));
        assert(!notification_attention(p.mode[a],2,0));
    }
    p.mode[NOTIFY_QQ]=NOTIFY_OFF;
    assert(!notification_attention(p.mode[NOTIFY_QQ],0,0));
    p.mode[NOTIFY_QQ]=255;
    assert(!notification_valid(&p));
    puts("PASS notification classes, defaults, ANCS flags and persisted mode validation");
}
