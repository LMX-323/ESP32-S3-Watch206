// Opt-in A/B clock override for the exact CO5300 QSPI panel. No BSP fork.
#include "esp_lcd_io_spi.h"
#ifndef WATCH206_QSPI_HZ
#define WATCH206_QSPI_HZ 40000000
#endif
#if WATCH206_QSPI_HZ != 40000000
esp_err_t __real_esp_lcd_new_panel_io_spi(esp_lcd_spi_bus_handle_t bus,
    const esp_lcd_panel_io_spi_config_t *cfg, esp_lcd_panel_io_handle_t *out);
esp_err_t __wrap_esp_lcd_new_panel_io_spi(esp_lcd_spi_bus_handle_t bus,
    const esp_lcd_panel_io_spi_config_t *cfg, esp_lcd_panel_io_handle_t *out) {
    if(!cfg || !cfg->flags.quad_mode || cfg->cs_gpio_num!=12 ||
       cfg->lcd_cmd_bits!=32 || cfg->lcd_param_bits!=8 || cfg->pclk_hz!=40000000)
        return __real_esp_lcd_new_panel_io_spi(bus,cfg,out);
    esp_lcd_panel_io_spi_config_t tuned=*cfg;
    tuned.pclk_hz=WATCH206_QSPI_HZ;
    esp_err_t err=__real_esp_lcd_new_panel_io_spi(bus,&tuned,out);
    if(err==ESP_OK) ESP_LOGI(TAG,"QSPI requested %u Hz",tuned.pclk_hz);
    else {
        ESP_LOGW(TAG,"QSPI %u Hz init failed (%s); retry original 40 MHz",tuned.pclk_hz,esp_err_to_name(err));
        err=__real_esp_lcd_new_panel_io_spi(bus,cfg,out);
    }
    return err;
}
#endif

#ifndef WATCH206_FRAME_TEST
#include <stdatomic.h>
static atomic_uint dma_frames, dma_last_ms;
extern void __real_lv_display_flush_ready(lv_display_t *);
void __wrap_lv_display_flush_ready(lv_display_t *display){
    // As in the original USB frame-test wrapper: count only the last DMA chunk.
    if(lv_display_flush_is_last(display)){
        atomic_fetch_add_explicit(&dma_frames,1,memory_order_relaxed);
        atomic_store_explicit(&dma_last_ms,(uint32_t)(esp_timer_get_time()/1000),memory_order_relaxed);
    }
    __real_lv_display_flush_ready(display);
}
#endif
