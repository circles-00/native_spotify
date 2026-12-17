#ifndef NATIVE_SHAZAM_H
#define NATIVE_SHAZAM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// NOTE: 16 kHz mono 16-bit PCM acoustic signature generator; caller frees returned data URI.

#define SHAZAM_SAMPLE_RATE 16000u

char *shazam_signature_uri(const int16_t *samples, size_t sample_count, unsigned *out_sample_ms);

#endif
