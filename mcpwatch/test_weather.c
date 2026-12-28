// Host test with the firmware's cJSON and real or synthetic wttr.in j2 bodies.
#include <assert.h>
#include <stdio.h>
#include "weather_data.h"
#include "lvgl.h"
#include "watch.h"

static bool has_label(lv_obj_t *obj,const char *text){
    if(lv_obj_check_type(obj,&lv_label_class) && !strcmp(lv_label_get_text(obj),text))return true;
    for(uint32_t i=0;i<lv_obj_get_child_count(obj);i++)
        if(has_label(lv_obj_get_child(obj,i),text))return true;
    return false;
}

static void check_display(weather_reading r){
    char expected[16];
    snprintf(expected,sizeof expected,"%d°C",r.celsius);
    watch_weather(r.sky,r.celsius,true);
    assert(has_label(lv_screen_active(),expected));
    watch_weather(0,0,false);
    assert(has_label(lv_screen_active(),"--°C"));
    assert(!has_label(lv_screen_active(),expected));
}

static void check(const char *temp,const char *code,int sky,int degrees){
    char body[256];
    int n=snprintf(body,sizeof body,
        "{\"current_condition\":[{\"FeelsLikeC\":\"28\",\"temp_C\":%s,\"weatherCode\":%s}]}",temp,code);
    weather_reading r={0};
    assert(weather_parse(body,n,&r)==(sky!=0));
    assert(r.sky==sky && r.celsius==degrees);
}

int main(int argc,char **argv){
    check("\"7\"","\"113\"",1,7);
    check("\"-12\"","\"119\"",2,-12);
    check("\"0\"","\"248\"",2,0);
    check("\"+18\"","\"296\"",3,18);
    check("\"-3\"","\"338\"",3,-3);
    check("null","\"113\"",0,0);
    check("\"\"","\"113\"",0,0);
    check("\"-130\"","\"113\"",0,0);
    check("\"10C\"","\"113\"",0,0);
    check("\"10\"","\"999\"",0,0);
    check("\"10\"","null",0,0);
    const char *bad[]={"","<html>bad gateway</html>","{}","{\"current_condition\":[]}","{\"current_condition\":[{"};
    weather_reading r;
    for(unsigned i=0;i<sizeof bad/sizeof *bad;i++)assert(!weather_parse(bad[i],strlen(bad[i]),&r));
    puts("PASS weather parser");
    lv_init();
    lv_display_create(410,502);
    lv_indev_create();
    watch_init(&(watch_data){.month=1,.day=1,.battery=87,.quota=-1});
    assert(has_label(lv_screen_active(),"--°C"));
    check_display((weather_reading){2,-12});
    check_display((weather_reading){3,0});
    if(argc==2){
        FILE *file=fopen(argv[1],"rb");
        assert(file);
        char body[8193];
        size_t n=fread(body,1,sizeof body,file);
        fclose(file);
        assert(n<sizeof body);
        body[n]=0;
        assert(weather_parse(body,n,&r));
        check_display(r);
        printf("PASS j2 response (%zu bytes): %d C, icon %d\n",n,r.celsius,r.sky);
    }
    watch_show(PICKER);
    assert(has_label(lv_screen_active(),"本地 °C"));
    puts("PASS Mono home, expired reading and widget name");
    return 0;
}
