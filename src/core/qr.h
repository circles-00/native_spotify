#ifndef NATIVE_QR_H
#define NATIVE_QR_H

#include <stdbool.h>
#include <stdint.h>

// Version 10 holds 213 bytes at the medium error level, which is plenty for
// a Spotify invite link and keeps the code large enough to scan from a screen.
#define QR_VERSION_MAX 10
#define QR_SIZE_MAX (QR_VERSION_MAX * 4 + 17)

typedef struct {
    unsigned size;
    uint8_t dark[QR_SIZE_MAX * QR_SIZE_MAX];
} QrCode;

// Encodes UTF-8 text. Returns false and leaves size at zero when the text is
// empty or too long, so callers can simply skip drawing.
bool qr_encode(const char *text, QrCode *out);

static inline bool qr_dark(const QrCode *code, unsigned x, unsigned y) {
    return x < code->size && y < code->size && code->dark[y * code->size + x] != 0;
}

#endif
