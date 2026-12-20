#include "shazam.h"
#include "shazam_internal.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define MAX_STORED_PEAKS_PER_BAND 4096u
#define MAX_EXPORT_PEAKS_PER_BAND 1024u
#define MIN_SIGNATURE_SAMPLES (SHAZAM_FFT_SIZE + SHAZAM_HOP_SIZE * 48u)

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

struct ShazamSession {
    unsigned input_sample_rate;
    float input_gain;
    ShazamDspTables tables;
    ShazamBiquad hpf;
    ShazamDecimator3 dec;
    float window_pcm[SHAZAM_FFT_SIZE];
    float hop_buf[SHAZAM_HOP_SIZE];
    size_t hop_fill;
    float *fft_ring;
    float *spread_ring;
    unsigned num_spread;
    size_t total_samples;
    PeakList bands[SHAZAM_BAND_COUNT];
};

static void peak_list_push(PeakList *list, uint32_t pass, uint16_t mag, uint16_t bin) {
    if (list->count >= MAX_STORED_PEAKS_PER_BAND) {
        return;
    }

    if (list->count == list->capacity) {
        size_t next = list->capacity ? list->capacity * 2u : 64u;
        Peak *grown = realloc(list->items, next * sizeof(*grown));

        if (!grown) {
            return;
        }

        list->items = grown;
        list->capacity = next;
    }

    list->items[list->count++] = (Peak){pass, mag, bin};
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

    size_t next = buf->capacity ? buf->capacity * 2u : 512u;

    while (next < buf->size + extra) {
        next *= 2u;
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
    if (buf->failed || offset + 4u > buf->size) {
        return;
    }

    buf->data[offset] = (uint8_t)(v & 0xffu);
    buf->data[offset + 1u] = (uint8_t)((v >> 8) & 0xffu);
    buf->data[offset + 2u] = (uint8_t)((v >> 16) & 0xffu);
    buf->data[offset + 3u] = (uint8_t)((v >> 24) & 0xffu);
}

static char *encode_data_uri(const uint8_t *data, size_t size) {
    static const char prefix[] = "data:audio/vnd.shazam.sig;base64,";
    static const char table[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t prefix_len = sizeof(prefix) - 1u;
    size_t b64_len = ((size + 2u) / 3u) * 4u;
    char *out = malloc(prefix_len + b64_len + 1u);

    if (!out) {
        return NULL;
    }

    memcpy(out, prefix, prefix_len);
    char *dst = out + prefix_len;

    for (size_t i = 0; i < size; i += 3u) {
        uint32_t a = data[i];
        uint32_t b = i + 1u < size ? data[i + 1u] : 0u;
        uint32_t c = i + 2u < size ? data[i + 2u] : 0u;
        uint32_t triple = (a << 16) | (b << 8) | c;

        *dst++ = table[(triple >> 18) & 0x3fu];
        *dst++ = table[(triple >> 12) & 0x3fu];
        *dst++ = i + 1u < size ? table[(triple >> 6) & 0x3fu] : '=';
        *dst++ = i + 2u < size ? table[triple & 0x3fu] : '=';
    }

    *dst = 0;
    return out;
}

static void extract_peaks_at_lag(const ShazamSession *s, unsigned lag,
                                 PeakList out_bands[SHAZAM_BAND_COUNT]) {
    static const int freq_dists[4] = {2, 3, 6, 9};
    static const int time_dists[7] = {4, 7, 14, 21, 28, 35, 42};

    if (s->num_spread <= lag) {
        return;
    }

    unsigned ref_lag = lag + 3u;
    unsigned frame_index = s->num_spread - 1u - lag;
    const float *candidate =
        s->fft_ring +
        (size_t)((s->num_spread + SHAZAM_RING_SIZE - 1u - lag) % SHAZAM_RING_SIZE) * SHAZAM_FFT_HALF;
    const float *reference =
        s->spread_ring +
        (size_t)((s->num_spread + SHAZAM_RING_SIZE - 1u - ref_lag) % SHAZAM_RING_SIZE) * SHAZAM_FFT_HALF;

    // Bins 31..710 cover 242 Hz..5547 Hz with full +/-10 neighbor margin.
    for (unsigned bin = 31u; bin <= 710u; ++bin) {
        float val = candidate[bin];
        int below = (int)bin - 1;

        if (val < (1.0f / 64.0f) || val < reference[below]) {
            continue;
        }

        bool is_peak = true;

        for (unsigned k = 0; k < 4u; ++k) {
            int d = freq_dists[k];

            if (val <= reference[below - d] || val <= reference[below + d]) {
                is_peak = false;
                break;
            }
        }

        if (!is_peak) {
            continue;
        }

        for (unsigned k = 0; k < 7u; ++k) {
            unsigned lag_hi = ref_lag + (unsigned)time_dists[k];
            const float *f_hi = s->spread_ring + (size_t)((s->num_spread + SHAZAM_RING_SIZE - 1u - lag_hi) %
                                                          SHAZAM_RING_SIZE) *
                                                     SHAZAM_FFT_HALF;

            if (val <= f_hi[below]) {
                is_peak = false;
                break;
            }

            if ((int)ref_lag >= time_dists[k]) {
                unsigned lag_lo = ref_lag - (unsigned)time_dists[k];
                const float *f_lo =
                    s->spread_ring +
                    (size_t)((s->num_spread + SHAZAM_RING_SIZE - 1u - lag_lo) % SHAZAM_RING_SIZE) *
                        SHAZAM_FFT_HALF;

                if (val <= f_lo[below]) {
                    is_peak = false;
                    break;
                }
            }
        }

        if (!is_peak) {
            continue;
        }

        double c_val = val > (1.0f / 64.0f) ? (double)val : (1.0 / 64.0);
        double b_val = candidate[bin - 1u] > (1.0f / 64.0f) ? (double)candidate[bin - 1u] : (1.0 / 64.0);
        double a_val = candidate[bin + 1u] > (1.0f / 64.0f) ? (double)candidate[bin + 1u] : (1.0 / 64.0);
        double mag = log(c_val) * 1477.3 + 6144.0;
        double mag_before = log(b_val) * 1477.3 + 6144.0;
        double mag_after = log(a_val) * 1477.3 + 6144.0;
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
            peak_list_push(&out_bands[band], frame_index, (uint16_t)mag, (uint16_t)refined_bin);
        }
    }
}

static void process_hop(ShazamSession *s) {
    static const unsigned spread_back_lags[3] = {1u, 3u, 6u};

    memmove(s->window_pcm, s->window_pcm + SHAZAM_HOP_SIZE,
            (SHAZAM_FFT_SIZE - SHAZAM_HOP_SIZE) * sizeof(*s->window_pcm));
    memcpy(s->window_pcm + (SHAZAM_FFT_SIZE - SHAZAM_HOP_SIZE), s->hop_buf,
           SHAZAM_HOP_SIZE * sizeof(*s->window_pcm));

    float windowed[SHAZAM_FFT_SIZE];
    float re[SHAZAM_FFT_HALF];
    float im[SHAZAM_FFT_HALF];

    for (unsigned i = 0; i < SHAZAM_FFT_SIZE; ++i) {
        windowed[i] = s->window_pcm[i] * s->tables.hann[i];
    }

    shazam_dsp_rfft_2048(&s->tables, windowed, re, im);

    float power_buf[SHAZAM_FFT_HALF];
    float spread_buf[SHAZAM_FFT_HALF];

    for (unsigned b = 0; b < SHAZAM_FFT_HALF; ++b) {
        float power = (re[b] * re[b] + im[b] * im[b]) / 131072.0f;
        power_buf[b] = power > 1e-10f ? power : 1e-10f;
        spread_buf[b] = power_buf[b];
    }

    for (unsigned b = 0; b + 2u < SHAZAM_FFT_HALF; ++b) {
        float m = power_buf[b];

        if (power_buf[b + 1u] > m) {
            m = power_buf[b + 1u];
        }

        if (power_buf[b + 2u] > m) {
            m = power_buf[b + 2u];
        }

        spread_buf[b] = m;
    }

    ++s->num_spread;

    unsigned cur_slot = (s->num_spread + SHAZAM_RING_SIZE - 1u) % SHAZAM_RING_SIZE;
    memcpy(s->fft_ring + (size_t)cur_slot * SHAZAM_FFT_HALF, power_buf, SHAZAM_FFT_HALF * sizeof(*power_buf));
    memcpy(s->spread_ring + (size_t)cur_slot * SHAZAM_FFT_HALF, spread_buf,
           SHAZAM_FFT_HALF * sizeof(*spread_buf));

    // NOTE: Cascade running max through lags 1 -> 3 -> 6 so every spread slot
    // covers all 7 consecutive frames [k..k+6] without gaps.
    for (unsigned o = 0; o < 3u; ++o) {
        unsigned slot = (s->num_spread + SHAZAM_RING_SIZE - 1u - spread_back_lags[o]) % SHAZAM_RING_SIZE;
        float *earlier = s->spread_ring + (size_t)slot * SHAZAM_FFT_HALF;

        for (unsigned b = 0; b < SHAZAM_FFT_HALF; ++b) {
            if (spread_buf[b] > earlier[b]) {
                earlier[b] = spread_buf[b];
            } else {
                spread_buf[b] = earlier[b];
            }
        }
    }

    extract_peaks_at_lag(s, 45u, s->bands);
}

ShazamSession *shazam_session_create(unsigned input_sample_rate, float input_gain) {
    if (input_sample_rate != SHAZAM_SAMPLE_RATE && input_sample_rate != SHAZAM_CAPTURE_RATE_48K) {
        return NULL;
    }

    ShazamSession *s = calloc(1, sizeof(*s));

    if (!s) {
        return NULL;
    }

    s->fft_ring = calloc(SHAZAM_RING_SIZE * SHAZAM_FFT_HALF, sizeof(*s->fft_ring));
    s->spread_ring = calloc(SHAZAM_RING_SIZE * SHAZAM_FFT_HALF, sizeof(*s->spread_ring));

    if (!s->fft_ring || !s->spread_ring) {
        shazam_session_destroy(s);
        return NULL;
    }

    s->input_sample_rate = input_sample_rate;
    s->input_gain = input_gain > 0.0f ? input_gain : 1.0f;
    shazam_dsp_init_tables(&s->tables);
    return s;
}

static void ingest_16k_sample(ShazamSession *s, float raw_sample, double *sum_sq) {
    float filtered = shazam_dsp_biquad_step(&s->hpf, &s->tables, raw_sample);
    float scaled = filtered * s->input_gain;
    double norm = (double)scaled / 32768.0;
    *sum_sq += norm * norm;

    s->hop_buf[s->hop_fill++] = scaled;
    s->total_samples++;

    if (s->hop_fill == SHAZAM_HOP_SIZE) {
        process_hop(s);
        s->hop_fill = 0;
    }
}

float shazam_session_feed(ShazamSession *session, const int16_t *samples, size_t sample_count) {
    if (!session || !samples || sample_count == 0) {
        return 0.0f;
    }

    double sum_sq = 0.0;
    size_t processed_16k = 0;

    if (session->input_sample_rate == SHAZAM_CAPTURE_RATE_48K) {
        float dec_buf[512];
        size_t offset = 0;

        while (offset < sample_count) {
            size_t chunk = sample_count - offset;

            if (chunk > 512u * 3u) {
                chunk = 512u * 3u;
            }

            size_t produced = shazam_dsp_decimate_3(&session->dec, &session->tables, samples + offset, chunk,
                                                    dec_buf, 512u);

            for (size_t i = 0; i < produced; ++i) {
                ingest_16k_sample(session, dec_buf[i], &sum_sq);
            }

            processed_16k += produced;
            offset += chunk;
        }
    } else {
        for (size_t i = 0; i < sample_count; ++i) {
            ingest_16k_sample(session, (float)samples[i], &sum_sq);
        }

        processed_16k = sample_count;
    }

    if (processed_16k == 0) {
        return 0.0f;
    }

    float rms = (float)sqrt(sum_sq / (double)processed_16k);
    return rms > 1.0f ? 1.0f : rms;
}

size_t shazam_session_sample_count(const ShazamSession *session) {
    return session ? session->total_samples : 0;
}

size_t shazam_session_peak_count(const ShazamSession *session) {
    if (!session) {
        return 0;
    }

    size_t total = 0;

    for (unsigned b = 0; b < SHAZAM_BAND_COUNT; ++b) {
        total += session->bands[b].count;
    }

    return total;
}

char *shazam_session_signature_uri(const ShazamSession *session, unsigned max_window_ms,
                                   unsigned *out_sample_ms) {
    if (out_sample_ms) {
        *out_sample_ms = 0;
    }

    if (!session || session->total_samples < MIN_SIGNATURE_SAMPLES) {
        return NULL;
    }

    uint32_t start_pass = 0;
    size_t export_samples = session->total_samples;

    if (max_window_ms > 0u) {
        size_t window_samples = ((size_t)max_window_ms * SHAZAM_SAMPLE_RATE) / 1000u;

        if (window_samples >= MIN_SIGNATURE_SAMPLES && window_samples < session->total_samples) {
            size_t dropped = session->total_samples - window_samples;
            start_pass = (uint32_t)(dropped / SHAZAM_HOP_SIZE);
            export_samples = session->total_samples - (size_t)start_pass * SHAZAM_HOP_SIZE;
        }
    }

    // Extract peaks from the latest tail frames (lags 44 down to 14, ~0.24 s)
    // without mutating the live streaming session, improving early-check match speed.
    PeakList tail_bands[SHAZAM_BAND_COUNT] = {0};

    for (unsigned lag = 44u; lag >= 14u; --lag) {
        extract_peaks_at_lag(session, lag, tail_bands);
    }

    ByteBuf content = {0};
    size_t exported_peaks = 0;

    for (unsigned b = 0; b < SHAZAM_BAND_COUNT; ++b) {
        const PeakList *main_list = &session->bands[b];
        const PeakList *tail_list = &tail_bands[b];
        size_t main_first = 0;
        size_t tail_first = 0;

        while (main_first < main_list->count && main_list->items[main_first].pass_number < start_pass) {
            main_first++;
        }

        while (tail_first < tail_list->count && tail_list->items[tail_first].pass_number < start_pass) {
            tail_first++;
        }

        size_t main_avail = main_list->count - main_first;
        size_t tail_avail = tail_list->count - tail_first;
        size_t combined = main_avail + tail_avail;

        if (combined == 0) {
            continue;
        }

        // If a band exceeded export cap, keep the most recent peaks in the window.
        if (combined > MAX_EXPORT_PEAKS_PER_BAND) {
            size_t skip = combined - MAX_EXPORT_PEAKS_PER_BAND;

            if (skip <= main_avail) {
                main_first += skip;
            } else {
                main_first = main_list->count;
                tail_first += skip - main_avail;
            }
        }

        ByteBuf chunk = {0};
        uint32_t prev_pass = 0;

        for (size_t i = main_first; i < main_list->count; ++i) {
            Peak p = main_list->items[i];
            uint32_t pass = p.pass_number - start_pass;
            uint32_t delta = pass >= prev_pass ? pass - prev_pass : 0u;

            if (delta >= 255u) {
                buf_u8(&chunk, 0xffu);
                buf_u32(&chunk, pass);
                prev_pass = pass;
                delta = 0u;
            }

            buf_u8(&chunk, (uint8_t)delta);
            buf_u16(&chunk, p.magnitude);
            buf_u16(&chunk, p.bin);
            prev_pass = pass;
            exported_peaks++;
        }

        for (size_t i = tail_first; i < tail_list->count; ++i) {
            Peak p = tail_list->items[i];
            uint32_t pass = p.pass_number - start_pass;
            uint32_t delta = pass >= prev_pass ? pass - prev_pass : 0u;

            if (delta >= 255u) {
                buf_u8(&chunk, 0xffu);
                buf_u32(&chunk, pass);
                prev_pass = pass;
                delta = 0u;
            }

            buf_u8(&chunk, (uint8_t)delta);
            buf_u16(&chunk, p.magnitude);
            buf_u16(&chunk, p.bin);
            prev_pass = pass;
            exported_peaks++;
        }

        buf_u32(&content, 0x60030040u + b);
        buf_u32(&content, (uint32_t)chunk.size);
        buf_reserve(&content, chunk.size + 4u);

        if (!content.failed && !chunk.failed) {
            memcpy(content.data + content.size, chunk.data, chunk.size);
            content.size += chunk.size;

            while (content.size % 4u != 0u) {
                buf_u8(&content, 0u);
            }
        } else {
            content.failed = true;
        }

        free(chunk.data);
    }

    for (unsigned b = 0; b < SHAZAM_BAND_COUNT; ++b) {
        free(tail_bands[b].items);
    }

    if (content.failed || content.size == 0 || exported_peaks == 0) {
        free(content.data);
        return NULL;
    }

    ByteBuf out = {0};
    buf_u32(&out, 0xcafe2580u);
    buf_u32(&out, 0u);
    buf_u32(&out, (uint32_t)(content.size + 8u));
    buf_u32(&out, 0x94119c00u);
    buf_u32(&out, 0u);
    buf_u32(&out, 0u);
    buf_u32(&out, 0u);
    buf_u32(&out, 3u << 27);
    buf_u32(&out, 0u);
    buf_u32(&out, 0u);
    buf_u32(&out, (uint32_t)(export_samples + (size_t)(SHAZAM_SAMPLE_RATE * 0.24)));
    buf_u32(&out, (15u << 19) + 0x40000u);

    // NOTE: Both container header and body lengths include the 8-byte body header.
    buf_u32(&out, 0x40000000u);
    buf_u32(&out, (uint32_t)(content.size + 8u));
    buf_reserve(&out, content.size);

    if (!out.failed) {
        memcpy(out.data + out.size, content.data, content.size);
        out.size += content.size;
    }

    free(content.data);

    if (out.failed || out.size <= 48u) {
        free(out.data);
        return NULL;
    }

    uint32_t crc = crc32_ieee(out.data + 8u, out.size - 8u);
    buf_write_u32_at(&out, 4u, crc);

    char *uri = encode_data_uri(out.data, out.size);
    free(out.data);

    if (uri && out_sample_ms) {
        *out_sample_ms = (unsigned)((export_samples * 1000u) / SHAZAM_SAMPLE_RATE);
    }

    return uri;
}

void shazam_session_destroy(ShazamSession *session) {
    if (!session) {
        return;
    }

    for (unsigned b = 0; b < SHAZAM_BAND_COUNT; ++b) {
        free(session->bands[b].items);
    }

    free(session->fft_ring);
    free(session->spread_ring);
    free(session);
}

char *shazam_signature_uri(const int16_t *samples, size_t sample_count, unsigned *out_sample_ms) {
    if (out_sample_ms) {
        *out_sample_ms = 0;
    }

    if (!samples || sample_count < MIN_SIGNATURE_SAMPLES) {
        return NULL;
    }

    ShazamSession *session = shazam_session_create(SHAZAM_SAMPLE_RATE, 1.0f);

    if (!session) {
        return NULL;
    }

    shazam_session_feed(session, samples, sample_count);
    char *uri = shazam_session_signature_uri(session, 0u, out_sample_ms);
    shazam_session_destroy(session);
    return uri;
}
