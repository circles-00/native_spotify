#include "shazam_internal.h"
#include "shazam.h"

#include <math.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static void init_hpf_120hz(ShazamDspTables *tables) {
    const double fc = 120.0;
    const double fs = (double)SHAZAM_SAMPLE_RATE;
    const double w0 = 2.0 * M_PI * fc / fs;
    const double c = cos(w0);
    const double s = sin(w0);
    const double alpha = s / sqrt(2.0);
    const double a0 = 1.0 + alpha;

    tables->hpf_b0 = (float)((1.0 + c) * 0.5 / a0);
    tables->hpf_b1 = (float)(-(1.0 + c) / a0);
    tables->hpf_b2 = (float)((1.0 + c) * 0.5 / a0);
    tables->hpf_a1 = (float)((-2.0 * c) / a0);
    tables->hpf_a2 = (float)((1.0 - alpha) / a0);
}

static void init_decimator_fir(ShazamDspTables *tables) {
    // 31-tap Blackman-windowed sinc low-pass at 6.5 kHz for 48 kHz -> 16 kHz decimation.
    const double fc = 6500.0 / (double)SHAZAM_CAPTURE_RATE_48K;
    const int half = (int)(SHAZAM_FIR_TAPS / 2u);
    double sum = 0.0;
    double coeffs[SHAZAM_FIR_TAPS];

    for (unsigned i = 0; i < SHAZAM_FIR_TAPS; ++i) {
        int m = (int)i - half;
        double sinc = (m == 0) ? (2.0 * fc) : (sin(2.0 * M_PI * fc * (double)m) / (M_PI * (double)m));
        double phase = (double)i / (double)(SHAZAM_FIR_TAPS - 1u);
        double blackman = 0.42 - 0.5 * cos(2.0 * M_PI * phase) + 0.08 * cos(4.0 * M_PI * phase);
        coeffs[i] = sinc * blackman;
        sum += coeffs[i];
    }

    for (unsigned i = 0; i < SHAZAM_FIR_TAPS; ++i) {
        tables->fir[i] = (float)(coeffs[i] / sum);
    }
}

void shazam_dsp_init_tables(ShazamDspTables *tables) {
    for (unsigned i = 0; i < SHAZAM_FFT_SIZE; ++i) {
        double angle = 2.0 * M_PI * (double)(i + 1u) / (double)(SHAZAM_FFT_SIZE + 1u);
        tables->hann[i] = 0.5f * (1.0f - (float)cos(angle));
    }

    unsigned j = 0;

    for (unsigned i = 0; i < SHAZAM_FFT_N_HALF; ++i) {
        tables->bitrev[i] = (uint16_t)j;
        unsigned bit = SHAZAM_FFT_N_HALF >> 1;

        while (j & bit) {
            j ^= bit;
            bit >>= 1;
        }

        j ^= bit;
    }

    for (unsigned k = 0; k < SHAZAM_FFT_N_HALF / 2u; ++k) {
        double angle = -2.0 * M_PI * (double)k / (double)SHAZAM_FFT_N_HALF;
        tables->tw_re[k] = (float)cos(angle);
        tables->tw_im[k] = (float)sin(angle);
    }

    for (unsigned k = 0; k <= SHAZAM_FFT_N_HALF / 2u; ++k) {
        double angle = M_PI * (double)k / (double)SHAZAM_FFT_N_HALF;
        tables->unpack_cos[k] = (float)cos(angle);
        tables->unpack_sin[k] = (float)sin(angle);
    }

    init_hpf_120hz(tables);
    init_decimator_fir(tables);
}

static void fft_1024_complex(const ShazamDspTables *tables, float *re, float *im) {
    for (unsigned i = 0; i < SHAZAM_FFT_N_HALF; ++i) {
        unsigned j = tables->bitrev[i];

        if (i < j) {
            float tr = re[i];
            float ti = im[i];
            re[i] = re[j];
            im[i] = im[j];
            re[j] = tr;
            im[j] = ti;
        }
    }

    for (unsigned len = 2; len <= SHAZAM_FFT_N_HALF; len <<= 1) {
        unsigned half = len >> 1;
        unsigned step = SHAZAM_FFT_N_HALF / len;

        for (unsigned i = 0; i < SHAZAM_FFT_N_HALF; i += len) {
            for (unsigned k = 0; k < half; ++k) {
                unsigned tw = k * step;
                float wr = tables->tw_re[tw];
                float wi = tables->tw_im[tw];
                unsigned u = i + k;
                unsigned v = u + half;

                float vr = re[v] * wr - im[v] * wi;
                float vi = re[v] * wi + im[v] * wr;

                re[v] = re[u] - vr;
                im[v] = im[u] - vi;
                re[u] += vr;
                im[u] += vi;
            }
        }
    }
}

void shazam_dsp_rfft_2048(const ShazamDspTables *tables, const float *input, float *out_re, float *out_im) {
    float z_re[SHAZAM_FFT_N_HALF];
    float z_im[SHAZAM_FFT_N_HALF];

    for (unsigned k = 0; k < SHAZAM_FFT_N_HALF; ++k) {
        z_re[k] = input[2u * k];
        z_im[k] = input[2u * k + 1u];
    }

    fft_1024_complex(tables, z_re, z_im);

    out_re[0] = z_re[0] + z_im[0];
    out_im[0] = 0.0f;
    out_re[SHAZAM_FFT_N_HALF] = z_re[0] - z_im[0];
    out_im[SHAZAM_FFT_N_HALF] = 0.0f;

    const unsigned quarter = SHAZAM_FFT_N_HALF / 2u;

    for (unsigned k = 1; k < quarter; ++k) {
        unsigned nk = SHAZAM_FFT_N_HALF - k;
        float e_r = 0.5f * (z_re[k] + z_re[nk]);
        float e_i = 0.5f * (z_im[k] - z_im[nk]);
        float o_r = 0.5f * (z_im[k] + z_im[nk]);
        float o_i = -0.5f * (z_re[k] - z_re[nk]);

        float c = tables->unpack_cos[k];
        float s = tables->unpack_sin[k];

        // Multiply O by W_{2N}^k = c - i*s.
        float wo_r = o_r * c + o_i * s;
        float wo_i = o_i * c - o_r * s;

        out_re[k] = e_r + wo_r;
        out_im[k] = e_i + wo_i;
        out_re[nk] = e_r - wo_r;
        out_im[nk] = -(e_i - wo_i);
    }

    out_re[quarter] = z_re[quarter];
    out_im[quarter] = -z_im[quarter];
}

void shazam_dsp_spread_time(float *ring, unsigned current, const float *spectrum) {
    static const unsigned lags[] = {1u, 3u, 6u};

    memcpy(ring + (size_t)current * SHAZAM_FFT_HALF, spectrum, SHAZAM_FFT_HALF * sizeof(*spectrum));

    // Carrying a previous maximum between lags suppresses peaks at extra offsets.
    for (size_t i = 0; i < sizeof(lags) / sizeof(lags[0]); ++i) {
        unsigned slot = (current + SHAZAM_RING_SIZE - lags[i]) % SHAZAM_RING_SIZE;
        float *earlier = ring + (size_t)slot * SHAZAM_FFT_HALF;

        for (unsigned bin = 0; bin < SHAZAM_FFT_HALF; ++bin) {
            if (spectrum[bin] > earlier[bin]) {
                earlier[bin] = spectrum[bin];
            }
        }
    }
}

float shazam_dsp_biquad_step(ShazamBiquad *state, const ShazamDspTables *tables, float x) {
    float y = tables->hpf_b0 * x + state->z1;
    state->z1 = tables->hpf_b1 * x - tables->hpf_a1 * y + state->z2;
    state->z2 = tables->hpf_b2 * x - tables->hpf_a2 * y;
    return y;
}

size_t shazam_dsp_decimate_3(ShazamDecimator3 *dec, const ShazamDspTables *tables, const int16_t *in_pcm,
                             size_t in_count, float *out_16k, size_t out_cap) {
    size_t produced = 0;

    for (size_t i = 0; i < in_count; ++i) {
        dec->ring[dec->pos] = (float)in_pcm[i];
        dec->pos = (dec->pos + 1u) % SHAZAM_FIR_TAPS;
        dec->phase++;

        if (dec->phase < 3u) {
            continue;
        }

        dec->phase = 0;

        if (produced >= out_cap) {
            break;
        }

        float acc = 0.0f;
        unsigned idx = dec->pos;

        for (unsigned t = 0; t < SHAZAM_FIR_TAPS; ++t) {
            acc += dec->ring[idx] * tables->fir[t];
            idx++;

            if (idx == SHAZAM_FIR_TAPS) {
                idx = 0;
            }
        }

        out_16k[produced++] = acc;
    }

    return produced;
}
