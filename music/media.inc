// Serial low-priority card jobs. Only the audio worker changes catalog lifetimes.
// A generation fence is drained before closing the filesystem.
enum { IO_IDLE, IO_READ, IO_WRITE, IO_SAVED };
static atomic_int io_state;
static atomic_uint epoch;
static unsigned art_epoch,art_serial,art_generation;
static char art_file[MUSIC_PATH];
static music_cover *ready_cover;
static bool wanted;
static bool superseded(void){return atomic_load(&epoch)!=art_epoch;}
static void cancel_cover(void){
    wanted=false;atomic_fetch_add(&epoch,1);
    guard();music_cover *old=ready_cover;ready_cover=NULL;unguard();
    cover_free(old);
}
static void want_cover(void){cancel_cover();wanted=true;}
music_cover *music_take_cover(music_info t){
    guard();
    music_cover *next=ready_cover;
    if(next && next->generation==t.generation && next->serial==t.serial)ready_cover=NULL;
    else next=NULL;
    unguard();return next;
}
static void media_run(void){
    if(atomic_load(&io_state)==IO_WRITE){
        change.result=write_sheet();
        atomic_store(&io_state,IO_SAVED);
        return;
    }
    music_cover *pic=cover_read(art_file,open_track_file,superseded);
    if(pic){
        pic->generation=art_generation;pic->serial=art_serial;
        guard();
        if(!superseded()){ready_cover=pic;pic=NULL;}
        unguard();cover_free(pic);
    }
    atomic_store(&io_state,IO_IDLE);
}
#ifdef ESP_PLATFORM
static bool media_running(void){
    int state=atomic_load(&io_state);return state==IO_READ || state==IO_WRITE;
}
static TaskHandle_t background;
static void media_worker(void *unused){
    (void)unused;
    for(;;){ulTaskNotifyTake(pdTRUE,portMAX_DELAY);media_run();}
}
#endif
static bool media_pending(void){
    return saving || wanted || atomic_load(&io_state)!=IO_IDLE;
}
static void media_pump(void){
    if(atomic_load(&io_state)==IO_SAVED){
        apply_change();atomic_store(&io_state,IO_IDLE);
    }
    if(atomic_load(&io_state)!=IO_IDLE || (!saving && !wanted))return;
#ifdef ESP_PLATFORM
    if(!background && xTaskCreateWithCaps(media_worker,"tf_media",24576,NULL,2,&background,
               MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT)!=pdPASS){
        wanted=false;
        if(saving){change.result=-1;apply_change();}
        return;
    }
#endif
    if(saving)atomic_store(&io_state,IO_WRITE);
    else{
        wanted=false;
        art_epoch=atomic_load(&epoch);
        art_serial=info.serial;art_generation=info.generation;
        strcpy(art_file,paths[info.index]);
        atomic_store(&io_state,IO_READ);
    }
#ifdef ESP_PLATFORM
    xTaskNotifyGive(background);
#else
    media_run();
    if(atomic_load(&io_state)==IO_SAVED){apply_change();atomic_store(&io_state,IO_IDLE);}
#endif
}
static void media_drain(void){
    cancel_cover();
    while(media_pending()){
        media_pump();
#ifdef ESP_PLATFORM
        if(media_pending())vTaskDelay(1);
#endif
    }
}
