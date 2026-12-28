#pragma once
#include <stdbool.h>
#include <stdint.h>

// In-process demo only. Fixed slot IDs map to synthetic threads 01..03.
// Sequence spans reconnects. A terminal turn may only be replaced by a newer turn.
enum { BR_VERSION=1, BR_TASKS=3, BR_TTL_MS=300000 };
enum { BR_UNKNOWN,BR_RUNNING,BR_WAITING,BR_FAILED,BR_DONE,BR_OFFLINE,BR_STALE };
typedef struct { uint32_t turn,state; } bridge_task;
typedef struct {
    uint32_t version,sequence;
    uint64_t sampled_ms; // local monotonic time
    bridge_task tasks[BR_TASKS];
    int32_t primary_used; // percent or -1
    uint64_t reset_utc;   // Unix seconds or 0
} bridge_snapshot;
bool bridge_receive(const bridge_snapshot *packet,bool demo_authorized);
void bridge_disconnect(void);
void bridge_refresh(void);
void bridge_select(int delta);
unsigned bridge_index(void);
unsigned bridge_state(void);
const char *bridge_status(bool abbreviated);
const char *bridge_title(void);
int bridge_quota(void);
uint64_t bridge_reset(void);
void bridge_expire(void);
