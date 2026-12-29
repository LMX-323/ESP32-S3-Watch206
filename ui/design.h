#pragma once
/* Shared RGB888 tokens. LVGL converts them to the panel's RGB565 format. */
#define WHITE 0xf4f6fa
#define GRAY 0xa7afbf
#define CARD 0x1e2327
#define MINT 0xb7f85b
#define SKY 0x82ceff
#define CORAL 0xff9667
#define DARK 0x070909
#define PANEL CARD
#define MUTED 0xa5afbf
#define TEAL 0x6ce5cf
#define LILAC 0xc3abff
#define GOLD 0xffc080
#define UI_TRACK 0x30343d
#define UI_LIGHT 0xffffff
#define UI_PRESSED 0x394758
#define UI_PRESSED_BRIGHT 0xe4f3f5
#define UI_DIM 0x565c67
#define UI_META (&watch_17)
#define UI_BODY (&watch_22)
#define UI_TITLE (&watch_34)
enum {
    UI_EDGE=20, UI_GAP=10, UI_INSET=16, UI_TIMER_CENTER_Y=168,
    UI_TILE_W=(W-2*UI_EDGE-UI_GAP)/2, UI_TILE_H=95, UI_TILE_R=29,
    UI_ROW_H=70, UI_ROW_R=16, UI_ROW_GAP=7, UI_ROW_X=20,
    UI_TRACK_W=W-2*UI_EDGE, UI_TRACK_H=67, UI_PILL_R=34
};
lv_obj_t *ui_surface(lv_obj_t *parent,int x,int y,int w,int h,int radius,
                     unsigned background,int action,bool bright);
lv_obj_t *ui_line(lv_obj_t *parent,int x,int y,int width,const lv_font_t *font,
                  unsigned color,const char *text,lv_text_align_t align);
void ui_header(const char *text);
