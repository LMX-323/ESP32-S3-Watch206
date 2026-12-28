#pragma once
#include "lvgl.h"
#include <string.h>
// Preserve explicit local overrides rather than comparing inherited styles.
static inline bool perf_num(lv_obj_t *o, lv_style_prop_t prop, int32_t n) {
    lv_style_value_t v;
    if(lv_obj_get_local_style_prop(o, prop, &v, LV_PART_MAIN)==LV_STYLE_RES_FOUND && v.num==n) return false;
    lv_obj_set_local_style_prop(o, prop, (lv_style_value_t){.num=n}, LV_PART_MAIN);
    return true;
}
static inline void perf_scale(lv_obj_t *o, int32_t n) {
    perf_num(o, LV_STYLE_TRANSFORM_SCALE_X, n);
    perf_num(o, LV_STYLE_TRANSFORM_SCALE_Y, n);
}
static inline void perf_label(lv_obj_t *o, const char *s) {
    const char *old=lv_label_get_text(o);
    // DOTS mode temporarily overwrites the label's original text.
    // If it ends in a dot, refresh rather than confuse displayed and source text.
    size_t n=old?strlen(old):0;
    bool may_be_truncated=old && n && old[n-1]=='.' &&
                          lv_label_get_long_mode(o)==LV_LABEL_LONG_MODE_DOTS;
    if(!old || may_be_truncated || strcmp(old,s))lv_label_set_text(o,s);
}
