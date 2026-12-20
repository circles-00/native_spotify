#include "qr.h"

#include "qrcodegen.h"

#include <string.h>

bool qr_encode(const char *text, QrCode *out) {
    out->size = 0;

    if (!text || !text[0]) {
        return false;
    }

    uint8_t code[qrcodegen_BUFFER_LEN_FOR_VERSION(QR_VERSION_MAX)];
    uint8_t scratch[qrcodegen_BUFFER_LEN_FOR_VERSION(QR_VERSION_MAX)];
    bool encoded = qrcodegen_encodeText(text, scratch, code, qrcodegen_Ecc_MEDIUM, qrcodegen_VERSION_MIN,
                                        QR_VERSION_MAX, qrcodegen_Mask_AUTO, true);

    if (!encoded) {
        return false;
    }

    int size = qrcodegen_getSize(code);

    if (size <= 0 || size > QR_SIZE_MAX) {
        return false;
    }

    memset(out->dark, 0, sizeof(out->dark));

    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            out->dark[y * size + x] = qrcodegen_getModule(code, x, y) ? 1 : 0;
        }
    }

    out->size = (unsigned)size;
    return true;
}
