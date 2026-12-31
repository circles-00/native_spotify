#include "frame_pacing.h"
#include "app.h"

#define FRAME_PACING_SMOOTH_CAP 165u
#define FRAME_PACING_LOW_POWER_CAP 60u

static unsigned normalize_refresh(unsigned refresh_hz) {
    return refresh_hz >= 24 && refresh_hz <= 1000 ? refresh_hz : 60;
}

static unsigned frame_divisor(unsigned refresh_hz, int mode) {
    unsigned cap = mode == FRAME_RATE_LOW_POWER ? FRAME_PACING_LOW_POWER_CAP : FRAME_PACING_SMOOTH_CAP;
    unsigned divisor = 1;

    while (refresh_hz / divisor > cap) {
        ++divisor;
    }

    return divisor;
}

unsigned frame_pacing_rate(unsigned refresh_hz, int mode) {
    unsigned refresh = normalize_refresh(refresh_hz);
    return refresh / frame_divisor(refresh, mode);
}

uint64_t frame_pacing_period_ns(unsigned refresh_hz, int mode) {
    unsigned refresh = normalize_refresh(refresh_hz);
    unsigned divisor = frame_divisor(refresh, mode);
    return (1000000000ULL * divisor + refresh / 2) / refresh;
}
