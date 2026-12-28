#pragma once
#include <stdint.h>
#include <stdbool.h>
void chrono_init(void);
void chrono_checkpoint(void);
void chrono_create(void);
void chrono_destroy(void);
void chrono_action(int action);
uint32_t chrono_elapsed(void);
unsigned chrono_laps(void);
bool chrono_running(void);
