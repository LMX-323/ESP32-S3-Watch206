#pragma once
#include <stdbool.h>
#include <stdint.h>

// Only the LVGL thread calls these functions. No filesystem, decoder or I2S work here.
enum { MUSIC_CAP=128, MUSIC_PATH=256, MUSIC_ROWS=8, MUSIC_LISTS=32, MUSIC_NAME=96, MUSIC_ALL=32 };
typedef enum {
    MUSIC_IDLE, MUSIC_SCAN, MUSIC_EMPTY, MUSIC_READY, MUSIC_OPENING, MUSIC_PLAYING,
    MUSIC_PAUSED, MUSIC_END, MUSIC_NO_CARD, MUSIC_REMOVED, MUSIC_INVALID,
    MUSIC_OUTPUT, MUSIC_NO_MEMORY
} music_state;
typedef enum {
    MUSIC_ENTER, MUSIC_LEAVE, MUSIC_REFRESH, MUSIC_SELECT, MUSIC_TOGGLE,
    MUSIC_PREV, MUSIC_NEXT, MUSIC_REPEAT,
    MUSIC_STOP, MUSIC_INTERRUPT, MUSIC_SEEK, MUSIC_FROM_LIST, MUSIC_SAVE, MUSIC_ART, MUSIC_HANDOFF, MUSIC_BATTERY
} music_op;
typedef struct {
    char name[MUSIC_NAME];
    uint8_t ids[MUSIC_CAP]; // 0..127 catalog, 128..255 unresolved entries
    unsigned count;
    bool readonly;
} music_sheet;
typedef struct {
    music_state state;
    unsigned count, index, position, seconds, duration, generation, serial;
    unsigned source,cursor,lists,revision,receipt;
    int result;
    uint8_t repeat; // 0 sequential, 1 repeat list, 2 repeat track
    bool limited, estimate, seeking;
} music_info;

#ifdef ESP_PLATFORM
// MCP2 capture task acquires exclusive ownership before touching audio_hw.
bool music_release_card(void);
bool music_voice_acquire(void);
void music_voice_release(void);
#endif
bool music_send(music_op op, unsigned index);
bool music_seek(music_info token,unsigned permille);
bool music_sheet_get(music_info token,unsigned id,music_sheet *out);
bool music_missing_path(music_info token,unsigned list,unsigned key,char *path);
bool music_choose(music_info token,unsigned list,unsigned row);
unsigned music_save(music_info token,unsigned list,const music_sheet *draft,bool remove);
bool music_select(unsigned generation, unsigned index);
music_info music_snapshot(void);
bool music_path(unsigned generation, unsigned index, char out[MUSIC_PATH]);
