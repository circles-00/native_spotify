#ifndef NATIVE_UI_FRAME_PACING_H
#define NATIVE_UI_FRAME_PACING_H

#include <stdint.h>

unsigned frame_pacing_rate(unsigned refresh_hz, int mode);
uint64_t frame_pacing_period_ns(unsigned refresh_hz, int mode);

#endif
