#ifndef NATIVE_ARTWORK_DISK_H
#define NATIVE_ARTWORK_DISK_H

#include <stdbool.h>
#include <stddef.h>

#define ARTWORK_DISK_SETS 256
#define ARTWORK_DISK_WAYS 4
#define ARTWORK_DISK_PAYLOAD_LIMIT (256 * 1024)

bool artwork_disk_load(const char *directory, const char *url, void **data, size_t *size);
bool artwork_disk_save(const char *directory, const char *url, const void *data, size_t size);

#endif
