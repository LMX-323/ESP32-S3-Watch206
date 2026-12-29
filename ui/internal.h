#pragma once
#include "watch.h"
#ifdef WATCH206_MUSIC
#include "music_view.h"
#include "transfer.h"
#endif
#include "bridge.h"
void watch_bridge_changed(void);
#ifdef WATCH206_MQTT
void mq_codex_create(void);
void mq_codex_update(void);
bool mq_back(void);
#endif
#include "lvgl.h"
#include "perf_ui.h"
#include "motion.h"
#include <stdio.h>
#include <string.h>
#ifdef WATCH206_MUSIC
LV_FONT_DECLARE(flow_21)
LV_FONT_DECLARE(music_21)
#endif
bool launcher_begin(void);
void launcher_scroll(int dy,bool release,int speed);
void launcher_cancel(void);
unsigned launcher_color(watch_page page);
void deck_entrance(int progress);
// A snapped launcher has at most three rows of three native-size sprites.
enum { SLIDE_TILES=9, SLIDE_TILE_WIDTH=84, SLIDE_TILE_HEIGHT=128 };
typedef struct {
    lv_obj_t *obj;
    lv_area_t ink;
    int pad,app;
    uint32_t tint;
} slide_tile;
int deck_slide_tiles(lv_area_t *viewport,slide_tile *tiles);
enum { CARD_LEAD=20 };
void deck_lead(int y);
void deck_follow(int distance);
void deck_ink(lv_obj_t *child,lv_area_t *bounds,bool near_only);
LV_FONT_DECLARE(card_18)
LV_FONT_DECLARE(card_20)
LV_FONT_DECLARE(card_21)
LV_FONT_DECLARE(metric_17)
LV_FONT_DECLARE(metric_28)
LV_FONT_DECLARE(metric_31)
LV_FONT_DECLARE(watch_17)
LV_FONT_DECLARE(watch_22)
LV_FONT_DECLARE(watch_34)
LV_FONT_DECLARE(watch_82)
LV_FONT_DECLARE(dial_48)
LV_FONT_DECLARE(dial_102)
LV_FONT_DECLARE(dial_126)
LV_FONT_DECLARE(dial_150)
#define W 410
#define H 502
// Transparent gesture targets with no drawable children.
#define UI_HIT_ONLY LV_OBJ_FLAG_USER_1
// During a joined swipe the page already supplies the black background.
// Measure the visible children of these sparse containers, not their padding.
#define UI_SPARSE LV_OBJ_FLAG_USER_2
#include "design.h"
#define C(x) lv_color_hex(x)
enum { MINUTE=1, SECOND=2, STEPS=4, POWER=8, COUNTDOWN=16, TASK=32, ALL=63 };
enum { TOGGLE=32, RESET, NEXT, PREV, APPLY, SLOT0, SLOT1, SLOT2, SAVE, CANCEL, BACK, FACE_COLOR, FACE_SECONDS, FACE_AOD, TASK_PREV, TASK_NEXT };
typedef struct {
    const char *name;
    unsigned color;
    unsigned events;
    void (*create)(void);
    void (*update)(unsigned);
    void (*hide)(void);
    void (*destroy)(void);
    bool listed;
} app;
extern const app registry[PAGE_COUNT];
extern watch_data data;
extern lv_obj_t *root;
lv_obj_t *box(lv_obj_t *,int,int,int,int,int,unsigned);
lv_obj_t *label(lv_obj_t *,int,int,int,const lv_font_t *,unsigned,const char *);
lv_obj_t *left(lv_obj_t *,int,int,int,const lv_font_t *,unsigned,const char *);
lv_obj_t *button(int,int,int,int,unsigned,const char *,int);
lv_obj_t *ring(lv_obj_t *,int,int,int,int,unsigned);
void ring_value(lv_obj_t *o,int target);
lv_obj_t *progress_track(lv_obj_t *parent,int x,int y,int w,int h,unsigned background,unsigned ink);
void progress_value(lv_obj_t *track,int width);
void change_value(lv_obj_t *o,const char *text,int direction);
void tap(lv_obj_t *,int);
void release_surface(lv_obj_t *o);
void request_from(lv_obj_t *o,int action);
void request(int);
bool gesture_cancelled(void);
bool gesture_navigating(void);
void subscribe(unsigned mask);
void face_create(void);
void face_update(unsigned);
void face_destroy(void);
void picker_create(void);
void editor_create(void);
void face_action(int);
void apply_face(void);
void face_begin(void);
void format_steps(char *buf,size_t size);


enum { RADIO=64, DND, SAVE_POWER, PRIVACY, MOTION, TIMEOUT, THEME, CARD_LEFT, CARD_RIGHT, REMOVE_ONE, REMOVE_ALL, ROW_FIRST=90 };
enum { LOWER_WRIST=89 };
#include "notices.h"
void shell_init(void);
void shell_mount(void);
void shell_update(unsigned changed);
void shell_command(int action);
void shell_notify(unsigned kind);
void shell_home(bool summary);
void face_notices_changed(bool animate);
void shell_open_summary(unsigned featured);
const notice *shell_summary(const char **source,const char **title,const char **detail);

void shell_dim(bool asleep);
void shell_intro(watch_page from,watch_page to);
void shell_park_home(void);
void shell_sync_home_notices(void);
void shell_sync_home_status(unsigned mask);
void shell_resume_home(void);
void landscape(lv_obj_t *p,int x,int y,int width,int height);
unsigned accent_color(void);
void glyph(lv_obj_t *p,int x,int y,int id,unsigned color);
void draw_glyph(lv_layer_t *l,int x,int y,int id,unsigned col);
void draw_launch_glyph(lv_layer_t *l,int x,int y,int id,unsigned col,int scale);
void release_launch_glyph(void);
void glyph_strokes(lv_layer_t *l,int x,int y,int id,unsigned col);

void power_note(wake_reason reason);

enum { WIFI=75, SUN, TEMP, CLOUD, RAIN, TRASH, CHECKMARK, MANAGE, SET_WIFI, SET_BT, TOP, BANNER, ALERT_OK, ALERT_END };
void status_update(unsigned);
void low_banner(void);
void deck_create(void);
void shell_prepare(watch_page page,lv_obj_t *parent);
void shell_discard(void);
bool launcher_icon(watch_page page,lv_area_t *bounds);
void shell_leave(watch_page next);
void status_front(void);
void shell_open_app(watch_page page);
void alert_show(bool alarm);
void alert_mount(void);
bool alert_active(void);
void alert_action(int action);
bool alarm_summary(char *out,const char **rule);
bool alarm_answer(bool snooze);
void bridge_summary(char *title,char *value);
lv_obj_t *notice_card(lv_obj_t *parent,const notice *n,int y,int action,bool expand);
void animate_ui(void *obj,lv_anim_exec_xcb_t cb,int start,int end,int ms);
int motion_duration(int ms);
void animate_from(void *obj,lv_anim_exec_xcb_t cb,int start,int end,int ms,
                  int tangent,lv_anim_completed_cb_t done);
void gesture_block(void);
bool settings_back(void);
bool alarm_edit_back(void);
void invalidate_history(void);
int mono_clock_y(void);
enum { STATUS_HEIGHT=47 };
void transition_status_changed(void);
void status_clock(bool show);
void hide_banner(void);
void timer_digits(lv_obj_t *o,unsigned sec);
void timer_digits_visible(bool show);
bool alert_exiting(void);
void push_detail(watch_page page);
void pop_detail(void);
bool picker_back(void);
bool picker_drag(int dx,int speed,bool released);
void picker_cancel(void);
void alarms_bookmark(void);
void alarms_forget(void);
