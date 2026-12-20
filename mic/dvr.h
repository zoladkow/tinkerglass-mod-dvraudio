/* SPDX-License-Identifier: AGPL-3.0-or-later */
#ifndef MICTEST_DVR_H
#define MICTEST_DVR_H
#include <stddef.h>
int dvr_record(void);                    /* the recorder: events on stdin; an exit code */
void dvr_last(char *out, size_t n);      /* how the last one went, a few lines */
void dvr_sd_text(char *out, size_t n);   /* whether files can go to the SD card */
#endif
