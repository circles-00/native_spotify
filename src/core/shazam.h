#ifndef NATIVE_SHAZAM_H
#define NATIVE_SHAZAM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// NOTE: 16 kHz (or 48 kHz decimated) mono 16-bit PCM acoustic signature generator.
// Caller frees returned data URI strings.

#define SHAZAM_SAMPLE_RATE 16000u
#define SHAZAM_CAPTURE_RATE_48K 48000u

typedef struct ShazamSession ShazamSession;

// One-shot 16 kHz signature generator.
char *shazam_signature_uri(const int16_t *samples, size_t sample_count, unsigned *out_sample_ms);

// Streaming session supporting 16 kHz or 48 kHz mono PCM16 input.
ShazamSession *shazam_session_create(unsigned input_sample_rate, float input_gain);

// Feeds raw PCM16 samples and returns post-HPF normalized RMS level in [0, 1].
float shazam_session_feed(ShazamSession *session, const int16_t *samples, size_t sample_count);

// Total 16 kHz processed samples ingested so far.
size_t shazam_session_sample_count(const ShazamSession *session);

// Total spectral peaks extracted across all bands so far.
size_t shazam_session_peak_count(const ShazamSession *session);

// Exports a Shazam signature data URI for the full stream (max_window_ms == 0)
// or the most recent max_window_ms milliseconds (rebased to frame 0).
char *shazam_session_signature_uri(const ShazamSession *session, unsigned max_window_ms,
                                   unsigned *out_sample_ms);

void shazam_session_destroy(ShazamSession *session);

#endif
