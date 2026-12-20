/* What the hook in dji_glasses tells the recorder, over its stdin. SPDX-License-Identifier: AGPL-3.0-or-later */
#ifndef MICTEST_EVENT_H
#define MICTEST_EVENT_H
#include <stdint.h>
enum { EV_START = 1, EV_TIME, EV_STOP, EV_IDLE };
typedef struct {
    int64_t mono_ns;       /* CLOCK_MONOTONIC when DJI told */
    int32_t kind, ms;      /* EV_TIME: the DVR's own time */
} event_t;
#endif
