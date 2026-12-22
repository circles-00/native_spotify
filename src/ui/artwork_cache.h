#ifndef NATIVE_ARTWORK_CACHE_H
#define NATIVE_ARTWORK_CACHE_H

#include "artwork.h"

void artwork_reset(unsigned session_revision);
void artwork_begin_frame(const char *const *priority_urls, unsigned count);
void artwork_pin(const char *url);
void artwork_retain(const char *url);
void artwork_leave_view(void);
bool artwork_visit(const char *url, unsigned side, void (*paint)(void *, const Image *), void *context);
uint32_t artwork_backdrop(uint32_t average);
bool artwork_color(const char *url, uint32_t *color);

#endif
