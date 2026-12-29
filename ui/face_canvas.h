#pragma once
#include "lvgl.h"
// Optional artwork only. Keep it out of the panel DMA allocation pool.
void *artwork_alloc(size_t bytes);
void artwork_release(const void *src,void *data);
#if LV_USE_CANVAS
// Optional RGB565 artwork owned by the widget. NULL selects direct drawing.
lv_obj_t *face_canvas(lv_obj_t *parent,int x,int y,int width,int height,lv_event_cb_t render);
void face_canvas_refresh(lv_obj_t *canvas);
#endif
