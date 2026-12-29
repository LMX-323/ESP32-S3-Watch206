// Included by player.c. Only the audio task mounts/ejects the card or uses I2S.
// FatFs serializes file I/O. Never query the raw SD bus during background file I/O.
#include "bsp/esp-bsp.h"
#include "upstream/audio_hw.h"
#include "sdmmc_cmd.h"
#include "esp_pm.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/idf_additions.h"
#include <dirent.h>
#if CONFIG_BSP_SD_FORMAT_ON_MOUNT_FAIL || !CONFIG_FATFS_API_ENCODING_UTF_8
#error "Music requires UTF-8 filenames and non-formatting SD mount"
#endif
#define ROOT_DIR BSP_SD_MOUNT_POINT
#define open_track(p) fopen(p,"rb")
static portMUX_TYPE mux=portMUX_INITIALIZER_UNLOCKED;
#define guard() portENTER_CRITICAL(&mux)
#define unguard() portEXIT_CRITICAL(&mux)
static QueueHandle_t inbox;
static esp_pm_lock_handle_t awake;
static bool held;
static esp_codec_dev_handle_t output;
#include <stdatomic.h>
static atomic_flag audio_busy=ATOMIC_FLAG_INIT;
bool music_voice_acquire(void){
    for(int i=0;i<50;i++){
        if(!atomic_flag_test_and_set(&audio_busy))return true;
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    return false;
}
void music_voice_release(void){atomic_flag_clear(&audio_busy);}
static uint64_t now_ms(void){return esp_timer_get_time()/1000;}
static bool hold_io(bool on){
    if(held==on)return true;
    if(!awake && esp_pm_lock_create(ESP_PM_NO_LIGHT_SLEEP,0,"tf_audio",&awake)!=ESP_OK)return false;
    if((on?esp_pm_lock_acquire(awake):esp_pm_lock_release(awake))!=ESP_OK)return false;
    held=on;
    return true;
}
static bool mount_media(void){return bsp_sdcard_mount()==ESP_OK;}
static bool media_running(void);
static bool present(void){return bsp_sdcard && (media_running() || sdmmc_get_status(bsp_sdcard)==ESP_OK);}
static void eject_media(void){
    bsp_sdcard_unmount();
    bsp_sdcard=NULL;
}
static void close_output(void){
    if(output){
        esp_codec_dev_set_out_mute(output,true);
        esp_codec_dev_close(output);
        audio_spk_release();output=NULL;atomic_flag_clear(&audio_busy);
    }
}
static bool set_volume(unsigned vol){
    // 100% on the watch is deliberately below the hardware limit.
    return !output || (esp_codec_dev_set_out_vol(output,(int)vol*7/10)==ESP_CODEC_DEV_OK &&
                       esp_codec_dev_set_out_mute(output,!vol)==ESP_CODEC_DEV_OK);
}
static bool start_output(unsigned rate,unsigned vol){
    if(atomic_flag_test_and_set(&audio_busy))return false;
    output=audio_spk_acquire();
    if(!output){atomic_flag_clear(&audio_busy);return false;}
    esp_codec_dev_sample_info_t info={.sample_rate=rate,.channel=2,.bits_per_sample=16};
    return esp_codec_dev_open(output,&info)==ESP_CODEC_DEV_OK && set_volume(vol);
}
static bool emit_pcm(int16_t *samples,unsigned frames){
    return esp_codec_dev_write(output,samples,frames*4)==ESP_CODEC_DEV_OK;
}
static void drain_output(unsigned rate){
    // audio_hw uses four 240-frame TX DMA descriptors.
    vTaskDelay(pdMS_TO_TICKS(2+960000/rate)+1);
}
static bool walk(const char *dir,unsigned level){
    DIR *folder=opendir(dir);
    if(!folder)return false;
    bool ok=true;
    while(!at_limit()){
        errno=0;
        struct dirent *entry=readdir(folder);
        if(!entry){ok=errno==0;break;}
        if(!visit(dir,level,entry->d_name,entry->d_type==DT_DIR)){ok=false;break;}
        if(!(seen%32))vTaskDelay(1);
    }
    closedir(folder);
    return ok;
}
static void worker(void *unused){
    (void)unused;
    for(;;){
        command c;
        unsigned delay=wait_ms();
        if(xQueueReceive(inbox,&c,delay==UINT_MAX?portMAX_DELAY:pdMS_TO_TICKS(delay)))handle(c);
        else{
            step();
            if(info.seeking) vTaskDelay(1);
        }
    }
}
static bool submit(command c){
    if(!inbox){
        if(c.op!=MUSIC_ENTER && c.op!=MUSIC_BATTERY)return true;
        inbox=xQueueCreate(16,sizeof(command));
        if(!inbox)return false;
        // B16 permits external task stacks. No NVS or flash writes in this task.
        if(xTaskCreateWithCaps(worker,"tf_audio",16384,NULL,5,NULL,
                               MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT)!=pdPASS){
            vQueueDelete(inbox);inbox=NULL;return false;
        }
    }
    // Keep lifecycle/interrupt events deliverable even during rapid taps.
    if(c.op!=MUSIC_ENTER && c.op!=MUSIC_LEAVE && c.op!=MUSIC_INTERRUPT &&
       uxQueueSpacesAvailable(inbox)<4)return false;
    if(xQueueSend(inbox,&c,0)==pdPASS)return true;
    if(c.op==MUSIC_LEAVE || c.op==MUSIC_INTERRUPT){
        // Preserve pending edit requests; the worker consumes commands in order.
        return xQueueSend(inbox,&c,pdMS_TO_TICKS(15))==pdPASS;
    }
    return false;
}
