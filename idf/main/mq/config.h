#pragma once
// Leave this file free of private values. Optional private build profile is
// supplied separately. Never transmit the broker configuration over BLE.
#ifdef WATCH206_PRIVATE_MQTT
#include "private_profile.h"
#endif
#ifndef MQ_DEVICE
#define MQ_DEVICE "demo01"
#endif
#ifndef MQ_HOST
#define MQ_HOST ""
#define MQ_USERNAME ""
#define MQ_PASSWORD ""
#endif
#ifndef MQ_PORT
#define MQ_PORT 8883
#endif
#ifndef MQ_ALLOW_SLEEP
#define MQ_ALLOW_SLEEP 0
#endif
#define MQ_ROOT "watch206/v1/" MQ_DEVICE "/"
