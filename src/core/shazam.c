#include "shazam.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define FFT_SIZE 2048u
#define FFT_HALF 1025u
#define HOP_SIZE 128u
#define RING_SIZE 256u
#define BAND_COUNT 4u
#define MAX_PEAKS_PER_BAND 1024u

typedef struct {
    uint32_t pass_number;
    uint16_t magnitude;
    uint16_t bin;
} Peak;

typedef struct {
    Peak *items;
    size_t count;
    size_t capacity;
} PeakList;

static void peak_list_push(PeakList *list, uint32_t pass, uint16_t mag, uint16_t bin) {
    if (list->count >= MAX_PEAKS_PER_BAND) {
        return;
    }

    if (list->count == list->capacity) {
        size_t next = list->capacity ? list->capacity * 2 : 64;
        Peak *grown = realloc(list->items, next * sizeof(*grown));

        if (!grown) {
            return;
        }

        list->items = grown;
        list->capacity = next;
    }

    list->items[list->count++] = (Peak){pass, mag, bin};
}

/* In-place radix-2 Cooley-Tukey FFT for N = 2048. */
static void fft_2048(float *re, float *im) {
    unsigned j = 0;

    for (unsigned i = 1; i < FFT_SIZE; ++i) {
        unsigned bit = FFT_SIZE >> 1;

        while (j & bit) {
            j ^= bit;
            bit >>= 1;
        }

        j ^= bit;

        if (i < j) {
            float tr = re[i];
            float ti = im[i];
            re[i] = re[j];
            im[i] = im[j];
            re[j] = tr;
            im[j] = ti;
        }
    }

    for (unsigned len = 2; len <= FFT_SIZE; len <<= 1) {
        double angle = -2.0 * M_PI / (double)len;
        float wlen_r = (float)cos(angle);
        float wlen_i = (float)sin(angle);

        for (unsigned i = 0; i < FFT_SIZE; i += len) {
            float wr = 1.0f;
            float wi = 0.0f;
            unsigned half = len >> 1;

            for (unsigned k = 0; k < half; ++k) {
                unsigned u = i + k;
                unsigned v = u + half;
                float vr = re[v] * wr - im[v] * wi;
                float vi = re[v] * wi + im[v] * wr;

                re[v] = re[u] - vr;
                im[v] = im[u] - vi;
                re[u] += vr;
                im[u] += vi;

                float next_wr = wr * wlen_r - wi * wlen_i;
                wi = wr * wlen_i + wi * wlen_r;
                wr = next_wr;
            }
        }
    }
}

static uint32_t crc32_ieee(const uint8_t *data, size_t size) {
    uint32_t crc = 0xffffffffu;

    for (size_t i = 0; i < size; ++i) {
        crc ^= data[i];

        for (int b = 0; b < 8; ++b) {
            uint32_t mask = (uint32_t)-(int32_t)(crc & 1u);
            crc = (crc >> 1) ^ (0xedb88320u & mask);
        }
    }

    return ~crc;
}

typedef struct {
    uint8_t *data;
    size_t size;
    size_t capacity;
    bool failed;
} ByteBuf;

static void buf_reserve(ByteBuf *buf, size_t extra) {
    if (buf->failed || buf->size + extra <= buf->capacity) {
        return;
    }

    size_t next = buf->capacity ? buf->capacity * 2 : 512;

    while (next < buf->size + extra) {
        next *= 2;
    }

    uint8_t *grown = realloc(buf->data, next);

    if (!grown) {
        buf->failed = true;
        return;
    }

    buf->data = grown;
    buf->capacity = next;
}

static void buf_u8(ByteBuf *buf, uint8_t v) {
    buf_reserve(buf, 1);

    if (!buf->failed) {
        buf->data[buf->size++] = v;
    }
}

static void buf_u16(ByteBuf *buf, uint16_t v) {
    buf_reserve(buf, 2);

    if (!buf->failed) {
        buf->data[buf->size++] = (uint8_t)(v & 0xffu);
        buf->data[buf->size++] = (uint8_t)((v >> 8) & 0xffu);
    }
}

static void buf_u32(ByteBuf *buf, uint32_t v) {
    buf_reserve(buf, 4);

    if (!buf->failed) {
        buf->data[buf->size++] = (uint8_t)(v & 0xffu);
        buf->data[buf->size++] = (uint8_t)((v >> 8) & 0xffu);
        buf->data[buf->size++] = (uint8_t)((v >> 16) & 0xffu);
        buf->data[buf->size++] = (uint8_t)((v >> 24) & 0xffu);
    }
}

static void buf_write_u32_at(ByteBuf *buf, size_t offset, uint32_t v) {
    if (buf->failed || offset + 4 > buf->size) {
        return;
    }

    buf->data[offset] = (uint8_t)(v & 0xffu);
    buf->data[offset + 1] = (uint8_t)((v >> 8) & 0xffu);
    buf->data[offset + 2] = (uint8_t)((v >> 16) & 0xffu);
    buf->data[offset + 3] = (uint8_t)((v >> 24) & 0xffu);
}

static char *encode_data_uri(const uint8_t *data, size_t size) {
    static const char prefix[] = "data:audio/vnd.shazam.sig;base64,";
    static const char table[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t prefix_len = sizeof(prefix) - 1;
    size_t b64_len = ((size + 2) / 3) * 4;
    char *out = malloc(prefix_len + b64_len + 1);

    if (!out) {
        return NULL;
    }

    memcpy(out, prefix, prefix_len);
    char *dst = out + prefix_len;

    for (size_t i = 0; i < size; i += 3) {
        uint32_t a = data[i];
        uint32_t b = i + 1 < size ? data[i + 1] : 0;
        uint32_t c = i + 2 < size ? data[i + 2] : 0;
        uint32_t triple = (a << 16) | (b << 8) | c;

        *dst++ = table[(triple >> 18) & 0x3fu];
        *dst++ = table[(triple >> 12) & 0x3fu];
        *dst++ = i + 1 < size ? table[(triple >> 6) & 0x3fu] : '=';
        *dst++ = i + 2 < size ? table[triple & 0x3fu] : '=';
    }

    *dst = 0;
    return out;
}

char *shazam_signature_uri(const int16_t *samples, size_t sample_count, unsigned *out_sample_ms) {
    if (out_sample_ms) {
        *out_sample_ms = 0;
    }

    if (!samples || sample_count < FFT_SIZE + HOP_SIZE * 48) {
        return NULL;
    }

    float *hann = malloc(FFT_SIZE * sizeof(*hann));
    float *re = malloc(FFT_SIZE * sizeof(*re));
    float *im = malloc(FFT_SIZE * sizeof(*im));
    float *fft_ring = calloc(RING_SIZE * FFT_HALF, sizeof(*fft_ring));
    float *spread_ring = calloc(RING_SIZE * FFT_HALF, sizeof(*spread_ring));

    if (!hann || !re || !im || !fft_ring || !spread_ring) {
        free(hann);
        free(re);
        free(im);
        free(fft_ring);
        free(spread_ring);
        return NULL;
    }

    for (unsigned i = 0; i < FFT_SIZE; ++i) {
        hann[i] = 0.5f * (1.0f - (float)cos(2.0 * M_PI * (double)(i + 1) / (double)(FFT_SIZE + 1)));
    }

    PeakList bands[BAND_COUNT] = {0};
    unsigned num_spread = 0;

    static const int freq_dists[4] = {2, 3, 6, 9};
    static const int time_dists[7] = {4, 7, 14, 21, 28, 35, 42};
    static const unsigned spread_back_lags[3] = {1, 3, 6};

    int16_t window_pcm[FFT_SIZE] = {0};

    for (size_t pos = 0; pos + HOP_SIZE <= sample_count; pos += HOP_SIZE) {
        memmove(window_pcm, window_pcm + HOP_SIZE, (FFT_SIZE - HOP_SIZE) * sizeof(*window_pcm));
        memcpy(window_pcm + (FFT_SIZE - HOP_SIZE), samples + pos, HOP_SIZE * sizeof(*window_pcm));

        for (unsigned i = 0; i < FFT_SIZE; ++i) {
            re[i] = (float)window_pcm[i] * hann[i];
            im[i] = 0.0f;
        }

        fft_2048(re, im);

        float power_buf[FFT_HALF];
        float spread_buf[FFT_HALF];

        for (unsigned b = 0; b < FFT_HALF; ++b) {
            float power = (re[b] * re[b] + im[b] * im[b]) / 131072.0f;
            power_buf[b] = power > 1e-10f ? power : 1e-10f;
            spread_buf[b] = power_buf[b];
        }

        for (unsigned b = 0; b + 2 < FFT_HALF; ++b) {
            float m = power_buf[b];

            if (power_buf[b + 1] > m) {
                m = power_buf[b + 1];
            }

            if (power_buf[b + 2] > m) {
                m = power_buf[b + 2];
            }

            spread_buf[b] = m;
        }

        ++num_spread;

        for (unsigned o = 0; o < 3; ++o) {
            unsigned slot = (num_spread + RING_SIZE - 1 - spread_back_lags[o]) % RING_SIZE;
            float *earlier = spread_ring + (size_t)slot * FFT_HALF;

            for (unsigned b = 0; b < FFT_HALF; ++b) {
                if (spread_buf[b] > earlier[b]) {
                    earlier[b] = spread_buf[b];
                }
            }
        }

        unsigned cur_slot = (num_spread + RING_SIZE - 1) % RING_SIZE;
        memcpy(fft_ring + (size_t)cur_slot * FFT_HALF, power_buf, FFT_HALF * sizeof(*power_buf));
        memcpy(spread_ring + (size_t)cur_slot * FFT_HALF, spread_buf, FFT_HALF * sizeof(*spread_buf));

        if (num_spread <= 45) {
            continue;
        }

        unsigned frame_index = num_spread - 1 - 45;
        const float *candidate = fft_ring + (size_t)((num_spread + RING_SIZE - 1 - 45) % RING_SIZE) * FFT_HALF;
        const float *reference = spread_ring + (size_t)((num_spread + RING_SIZE - 1 - 48) % RING_SIZE) * FFT_HALF;

        for (unsigned bin = 10; bin <= 1014; ++bin) {
            float val = candidate[bin];
            int below = (int)bin - 1;

            if (val < (1.0f / 64.0f) || val < reference[below]) {
                continue;
            }

            bool is_peak = true;

            for (unsigned k = 0; k < 4; ++k) {
                int d = freq_dists[k];

                if (val <= reference[below - d] || val <= reference[below + d]) {
                    is_peak = false;
                    break;
                }
            }

            if (!is_peak) {
                continue;
            }

            for (unsigned k = 0; k < 7; ++k) {
                unsigned lag_lo = (unsigned)(48 - time_dists[k]);
                unsigned lag_hi = (unsigned)(48 + time_dists[k]);
                const float *f_lo = spread_ring + (size_t)((num_spread + RING_SIZE - 1 - lag_lo) % RING_SIZE) * FFT_HALF;
                const float *f_hi = spread_ring + (size_t)((num_spread + RING_SIZE - 1 - lag_hi) % RING_SIZE) * FFT_HALF;

                if (val <= f_lo[below] || val <= f_hi[below]) {
                    is_peak = false;
                    break;
                }
            }

            if (!is_peak) {
                continue;
            }

            double ln_c = log((double)val);
            double ln_b = log((double)candidate[bin - 1]);
            double ln_a = log((double)candidate[bin + 1]);
            double mag = (ln_c > (1.0 / 64.0) ? ln_c : (1.0 / 64.0)) * 1477.3 + 6144.0;
            double mag_before = (ln_b > (1.0 / 64.0) ? ln_b : (1.0 / 64.0)) * 1477.3 + 6144.0;
            double mag_after = (ln_a > (1.0 / 64.0) ? ln_a : (1.0 / 64.0)) * 1477.3 + 6144.0;
            double curvature = mag * 2.0 - mag_before - mag_after;

            if (curvature <= 0.0) {
                continue;
            }

            double vertex_offset = (mag_after - mag_before) * 32.0 / curvature;
            int refined_bin = (int)bin * 64 + (int)vertex_offset;

            if (refined_bin <= 0 || refined_bin >= 65535) {
                continue;
            }

            unsigned hz = ((unsigned)refined_bin * 125u) / 1024u;
            int band = -1;

            if (hz >= 250u && hz <= 519u) {
                band = 0;
            } else if (hz >= 520u && hz <= 1449u) {
                band = 1;
            } else if (hz >= 1450u && hz <= 3499u) {
                band = 2;
            } else if (hz >= 3500u && hz <= 5500u) {
                band = 3;
            }

            if (band >= 0 && mag > 0.0 && mag < 65535.0) {
                peak_list_push(&bands[band], frame_index, (uint16_t)mag, (uint16_t)refined_bin);
            }
        }
    }

    free(hann);
    free(re);
    free(im);
    free(fft_ring);
    free(spread_ring);

    size_t total_peaks = bands[0].count + bands[1].count + bands[2].count + bands[3].count;

    if (total_peaks == 0) {
        for (unsigned b = 0; b < BAND_COUNT; ++b) {
            free(bands[b].items);
        }

        return NULL;
    }

    ByteBuf content = {0};

    for (unsigned b = 0; b < BAND_COUNT; ++b) {
        if (bands[b].count == 0) {
            continue;
        }

        ByteBuf chunk = {0};
        uint32_t prev_pass = 0;

        for (size_t i = 0; i < bands[b].count; ++i) {
            Peak p = bands[b].items[i];
            uint32_t delta = p.pass_number >= prev_pass ? p.pass_number - prev_pass : 0;

            if (delta >= 255) {
                buf_u8(&chunk, 0xffu);
                buf_u32(&chunk, p.pass_number);
                prev_pass = p.pass_number;
                delta = 0;
            }

            buf_u8(&chunk, (uint8_t)delta);
            buf_u16(&chunk, p.magnitude);
            buf_u16(&chunk, p.bin);
            prev_pass = p.pass_number;
        }

        // FrequencyBand enum: _250_520 = 0 (0x60030040), _520_1450 = 1, _1450_3500 = 2, _3500_5500 = 3.
        buf_u32(&content, 0x60030040u + b);
        buf_u32(&content, (uint32_t)chunk.size);
        buf_reserve(&content, chunk.size + 4);

        if (!content.failed && !chunk.failed) {
            memcpy(content.data + content.size, chunk.data, chunk.size);
            content.size += chunk.size;

            while (content.size % 4 != 0) {
                buf_u8(&content, 0);
            }
        } else {
            content.failed = true;
        }

        free(chunk.data);
    }

    for (unsigned b = 0; b < BAND_COUNT; ++b) {
        free(bands[b].items);
    }

    if (content.failed || content.size == 0) {
        free(content.data);
        return NULL;
    }

    ByteBuf out = {0};
    // 48-byte RawSignatureHeader
    buf_u32(&out, 0xcafe2580u);
    buf_u32(&out, 0); // crc32 placeholder at offset 4
    buf_u32(&out, (uint32_t)(content.size + 8)); // size_minus_header
    buf_u32(&out, 0x94119c00u);
    buf_u32(&out, 0);
    buf_u32(&out, 0);
    buf_u32(&out, 0);
    buf_u32(&out, 3u << 27); // 16000 Hz sample rate ID
    buf_u32(&out, 0);
    buf_u32(&out, 0);
    buf_u32(&out, (uint32_t)(sample_count + (size_t)(SHAZAM_SAMPLE_RATE * 0.24)));
    buf_u32(&out, (15u << 19) + 0x40000u);

    // Inner container header: both header and body lengths include the 8-byte body header.
    buf_u32(&out, 0x40000000u);
    buf_u32(&out, (uint32_t)(content.size + 8));
    buf_reserve(&out, content.size);

    if (!out.failed) {
        memcpy(out.data + out.size, content.data, content.size);
        out.size += content.size;
    }

    free(content.data);

    if (out.failed || out.size <= 48) {
        free(out.data);
        return NULL;
    }

    uint32_t crc = crc32_ieee(out.data + 8, out.size - 8);
    buf_write_u32_at(&out, 4, crc);

    char *uri = encode_data_uri(out.data, out.size);
    free(out.data);

    if (uri && out_sample_ms) {
        *out_sample_ms = (unsigned)((sample_count * 1000u) / SHAZAM_SAMPLE_RATE);
    }

    return uri;
}
