#ifndef NATIVE_SHAZAM_H
#define NATIVE_SHAZAM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * Pure C17 Shazam-compatible acoustic signature generator (16 kHz mono 16-bit PCM).
 * Produces a base64 data URI ("data:audio/vnd.shazam.sig;base64,...") suitable for
 * Shazam's discovery endpoint without any external DSP library.
 */

#define SHAZAM_SAMPLE_RATE 16000u

/*
 * Generates a Shazam signature data URI from 16 kHz mono signed 16-bit PCM samples.
 * Returns a heap-allocated NUL-terminated string (caller frees with free()), or NULL
 * if the audio is too short or contains no detectable spectral peaks.
 */
char *shazam_signature_uri(const int16_t *samples, size_t sample_count, unsigned *out_sample_ms);

#endif
