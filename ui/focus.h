#pragma once
#include <stdint.h>
#include <stdbool.h>
void focus_init(void);
void focus_checkpoint(void);
void focus_create(void);
void focus_destroy(void);
void focus_action(int action);
uint32_t focus_remaining(void);
bool focus_running(void);
bool focus_resting(void);
void month_create(void);
void month_update(unsigned events);
