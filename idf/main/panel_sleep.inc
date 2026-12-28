// Experimental CO5300 sleep-in, sourced from the same-board engineering record.
 // Existing LVGL task owns all panel and display transitions.
static lv_timer_t *panel_sleep_timer;
static bool panel_dormant, panel_frozen, panel_sleep_pending;
static atomic_uint panel_sleeps,panel_wakes,panel_errors;
static esp_err_t panel_cmd(unsigned cmd,const void *p,size_t n){
    // Waveshare BSP QSPI uses 0x02 write opcode and 32-bit command.
    return esp_lcd_panel_io_tx_param(display_io,0x02000000u|((cmd&0xffu)<<8),p,n);
}
static void panel_freeze(bool freeze){
    lv_display_t *d=lv_display_get_default();
    if(!d || freeze==panel_frozen)return;
    lv_timer_t *r=lv_display_get_refr_timer(d);
    if(freeze){
        lv_display_enable_invalidation(d,false);
        if(r)lv_timer_pause(r);
    }else{
        lv_display_enable_invalidation(d,true);
        lv_obj_invalidate(lv_screen_active());
        if(r){lv_timer_resume(r);lv_timer_ready(r);}
    }
    panel_frozen=freeze;
}
static void panel_resume(void){
    if(panel_sleep_timer)lv_timer_pause(panel_sleep_timer);
    panel_sleep_pending=false;
    if(!panel_dormant)return;
    screen_power(true);
    esp_err_t e=panel_cmd(0x11,NULL,0);
    vTaskDelay(pdMS_TO_TICKS(120));
    // Restore GRAM through LVGL, not a framebuffer snapshot.
    if(e==ESP_OK)e=panel_cmd(0x29,NULL,0);
    if(e!=ESP_OK){
        atomic_fetch_add(&panel_errors,1);
        // The fallback follows the exact BSP reset/init/gap sequence.
        e=esp_lcd_panel_reset(display_panel);
        if(e==ESP_OK)e=esp_lcd_panel_init(display_panel);
        if(e==ESP_OK)e=esp_lcd_panel_set_gap(display_panel,0x16,0);
        if(e==ESP_OK)e=esp_lcd_panel_disp_on_off(display_panel,true);
    }
    if(e!=ESP_OK)ESP_LOGE(TAG,"Panel resume failed: %s",esp_err_to_name(e));
    panel_dormant=false;
    panel_freeze(false);
    atomic_fetch_add(&panel_wakes,1);
}
static void panel_enter(lv_timer_t *t){
    lv_timer_pause(t);panel_sleep_pending=false;
    if(!watch_asleep() || power_state()!=P_SLEEP || !system_saver() || panel_dormant)return;
    screen_power(true);
    // tx_param drains any queued DMA transaction before sending commands.
    panel_freeze(true);
    esp_err_t e=panel_cmd(0x28,NULL,0);
    if(e==ESP_OK)e=panel_cmd(0x10,NULL,0);
    if(e==ESP_OK){
        vTaskDelay(pdMS_TO_TICKS(120));
        panel_dormant=true;
        atomic_fetch_add(&panel_sleeps,1);
    }else{
        // Treat uncertain sleep entry as possibly asleep and try normal wake.
        atomic_fetch_add(&panel_errors,1);
        panel_dormant=true;
        panel_resume();
        bsp_display_brightness_set(0);
    }
    screen_power(false);
}
static void panel_schedule(bool want){
    if(!want){
        if(panel_sleep_timer)lv_timer_pause(panel_sleep_timer);
        panel_sleep_pending=false;
        return;
    }
    if(panel_dormant || panel_sleep_pending)return;
    if(!panel_sleep_timer)panel_sleep_timer=lv_timer_create(panel_enter,30000,NULL);
    if(panel_sleep_timer){
        panel_sleep_pending=true;
        lv_timer_set_period(panel_sleep_timer,30000);
        lv_timer_reset(panel_sleep_timer);
        lv_timer_resume(panel_sleep_timer);
    }
}
