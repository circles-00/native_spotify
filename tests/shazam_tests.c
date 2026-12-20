#include "shazam.h"
#include "shazam_internal.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define CHECK(condition)                                                                                     \
    do {                                                                                                     \
        if (!(condition)) {                                                                                  \
            fprintf(stderr, "Line %d failed: %s\n", __LINE__, #condition);                                   \
            exit(EXIT_FAILURE);                                                                              \
        }                                                                                                    \
    } while (0)

static void test_rfft_matches_dft(void) {
    ShazamDspTables tables;
    shazam_dsp_init_tables(&tables);

    float input[SHAZAM_FFT_SIZE];
    float out_re[SHAZAM_FFT_HALF];
    float out_im[SHAZAM_FFT_HALF];

    for (unsigned n = 0; n < SHAZAM_FFT_SIZE; ++n) {
        double t = (double)n / (double)SHAZAM_SAMPLE_RATE;
        double v = 800.0 * sin(2.0 * M_PI * 440.0 * t) + 500.0 * cos(2.0 * M_PI * 1920.0 * t) +
                   300.0 * sin(2.0 * M_PI * 4321.0 * t);
        if (n == 17u) {
            v += 1200.0;
        }
        input[n] = (float)(v * tables.hann[n]);
    }

    shazam_dsp_rfft_2048(&tables, input, out_re, out_im);

    static const unsigned check_bins[] = {0u, 1u, 31u, 56u, 245u, 512u, 553u, 710u, 1024u};

    for (size_t i = 0; i < sizeof(check_bins) / sizeof(check_bins[0]); ++i) {
        unsigned k = check_bins[i];
        double ref_re = 0.0;
        double ref_im = 0.0;

        for (unsigned n = 0; n < SHAZAM_FFT_SIZE; ++n) {
            double angle = -2.0 * M_PI * (double)k * (double)n / (double)SHAZAM_FFT_SIZE;
            ref_re += (double)input[n] * cos(angle);
            ref_im += (double)input[n] * sin(angle);
        }

        double err_re = fabs((double)out_re[k] - ref_re);
        double err_im = fabs((double)out_im[k] - ref_im);
        CHECK(err_re < 0.25);
        CHECK(err_im < 0.25);
    }
}

static double measure_48k_response(double freq_hz) {
    ShazamDspTables tables;
    shazam_dsp_init_tables(&tables);

    ShazamDecimator3 dec = {0};
    ShazamBiquad hpf = {0};
    const size_t n48 = 48000u;
    int16_t *pcm = malloc(n48 * sizeof(*pcm));
    float *out16 = malloc((n48 / 3u + 16u) * sizeof(*out16));
    CHECK(pcm && out16);

    for (size_t i = 0; i < n48; ++i) {
        double v = 10000.0 * sin(2.0 * M_PI * freq_hz * (double)i / 48000.0);
        pcm[i] = (int16_t)v;
    }

    size_t produced = shazam_dsp_decimate_3(&dec, &tables, pcm, n48, out16, n48 / 3u + 16u);
    CHECK(produced >= 15000u);

    double sum_sq = 0.0;
    size_t count = 0;

    // Skip initial filter transient (first 2000 16 kHz samples).
    for (size_t i = 0; i < produced; ++i) {
        float y = shazam_dsp_biquad_step(&hpf, &tables, out16[i]);

        if (i >= 2000u) {
            sum_sq += (double)y * (double)y;
            count++;
        }
    }

    free(pcm);
    free(out16);

    double rms = sqrt(sum_sq / (double)count);
    double expected_rms = 10000.0 / sqrt(2.0);
    return rms / expected_rms;
}

static void test_hpf_and_decimator(void) {
    double pass_1k = measure_48k_response(1000.0);
    double rumble_60 = measure_48k_response(60.0);
    double alias_18k = measure_48k_response(18000.0);

    CHECK(pass_1k > 0.92 && pass_1k < 1.05);
    CHECK(rumble_60 < 0.28);
    CHECK(alias_18k < 0.01);
}

static void fill_pulsed_music(int16_t *pcm, size_t count, unsigned sample_rate, double amplitude) {
    static const double freqs[4] = {380.0, 920.0, 2150.0, 4200.0};

    for (size_t i = 0; i < count; ++i) {
        double t = (double)i / (double)sample_rate;
        double sum = 0.0;

        for (unsigned f = 0; f < 4u; ++f) {
            double period = 0.55 + 0.13 * (double)f;
            double local = fmod(t + 0.11 * (double)f, period);
            double env = (local < 0.14) ? sin(M_PI * local / 0.14) : 0.0;
            sum += env * sin(2.0 * M_PI * freqs[f] * t);
        }

        double val = sum * amplitude;

        if (val > 32000.0) {
            val = 32000.0;
        } else if (val < -32000.0) {
            val = -32000.0;
        }

        pcm[i] = (int16_t)val;
    }
}

static void test_time_spread_keeps_lags_independent(void) {
    float *ring = calloc(SHAZAM_RING_SIZE * SHAZAM_FFT_HALF, sizeof(*ring));
    CHECK(ring != NULL);

    // A strong note immediately before wrap must not replace the quieter
    // note three and six hops before the new frame.
    float spectrum[SHAZAM_FFT_HALF] = {0};
    spectrum[100] = 20.0f;
    shazam_dsp_spread_time(ring, SHAZAM_RING_SIZE - 1u, spectrum);

    spectrum[100] = 3.0f;
    shazam_dsp_spread_time(ring, 0u, spectrum);

    CHECK(ring[100] == 3.0f);
    CHECK(ring[(SHAZAM_RING_SIZE - 1u) * SHAZAM_FFT_HALF + 100u] == 20.0f);
    CHECK(ring[(SHAZAM_RING_SIZE - 3u) * SHAZAM_FFT_HALF + 100u] == 3.0f);
    CHECK(ring[(SHAZAM_RING_SIZE - 6u) * SHAZAM_FFT_HALF + 100u] == 3.0f);

    free(ring);
}

static void test_quiet_signal_peak_recovery(void) {
    // Low-level burst signal whose peak FFT powers fall in [1/64, 1.0].
    // Regression test ensuring val is clamped BEFORE log(), not log(val) after.
    const size_t count = SHAZAM_SAMPLE_RATE * 2u;
    int16_t *pcm = calloc(count, sizeof(*pcm));
    CHECK(pcm != NULL);

    for (size_t i = 0; i < count; ++i) {
        double t = (double)i / (double)SHAZAM_SAMPLE_RATE;
        double local = fmod(t, 0.50);
        double env = (local >= 0.10 && local < 0.14) ? sin(M_PI * (local - 0.10) / 0.04) : 0.0;
        double s = env * (2.0 * sin(2.0 * M_PI * 880.0 * t) + 2.0 * sin(2.0 * M_PI * 2400.0 * t));
        pcm[i] = (int16_t)lrint(s);
    }

    ShazamSession *session = shazam_session_create(SHAZAM_SAMPLE_RATE, 0.25f);
    CHECK(session != NULL);

    shazam_session_feed(session, pcm, count);
    CHECK(shazam_session_peak_count(session) > 0u);

    unsigned sample_ms = 0;
    char *uri = shazam_session_signature_uri(session, 0u, &sample_ms);
    CHECK(uri != NULL);
    CHECK(sample_ms == 2000u);
    CHECK(strncmp(uri, "data:audio/vnd.shazam.sig;base64,", 33u) == 0);

    free(uri);
    shazam_session_destroy(session);
    free(pcm);
}

static void test_streaming_matches_oneshot(void) {
    const size_t count = SHAZAM_SAMPLE_RATE * 3u;
    int16_t *pcm = malloc(count * sizeof(*pcm));
    CHECK(pcm != NULL);
    fill_pulsed_music(pcm, count, SHAZAM_SAMPLE_RATE, 6000.0);

    unsigned oneshot_ms = 0;
    char *oneshot_uri = shazam_signature_uri(pcm, count, &oneshot_ms);
    CHECK(oneshot_uri != NULL);
    CHECK(oneshot_ms == 3000u);

    ShazamSession *session = shazam_session_create(SHAZAM_SAMPLE_RATE, 1.0f);
    CHECK(session != NULL);

    static const size_t chunks[] = {173u, 512u, 640u, 997u, 128u, 1500u};
    size_t pos = 0;
    size_t ci = 0;

    while (pos < count) {
        size_t n = chunks[ci % (sizeof(chunks) / sizeof(chunks[0]))];

        if (pos + n > count) {
            n = count - pos;
        }

        float rms = shazam_session_feed(session, pcm + pos, n);
        CHECK(rms >= 0.0f && rms <= 1.0f);
        pos += n;
        ci++;
    }

    CHECK(shazam_session_sample_count(session) == count);
    CHECK(shazam_session_peak_count(session) > 0u);

    unsigned stream_ms = 0;
    char *stream_uri = shazam_session_signature_uri(session, 0u, &stream_ms);
    CHECK(stream_uri != NULL);
    CHECK(stream_ms == oneshot_ms);
    CHECK(strcmp(stream_uri, oneshot_uri) == 0);

    free(oneshot_uri);
    free(stream_uri);
    shazam_session_destroy(session);
    free(pcm);
}

static void test_trailing_window_export(void) {
    const size_t count = SHAZAM_SAMPLE_RATE * 6u;
    int16_t *pcm = malloc(count * sizeof(*pcm));
    CHECK(pcm != NULL);
    fill_pulsed_music(pcm, count, SHAZAM_SAMPLE_RATE, 5500.0);

    ShazamSession *session = shazam_session_create(SHAZAM_SAMPLE_RATE, 1.0f);
    CHECK(session != NULL);
    shazam_session_feed(session, pcm, count);

    unsigned full_ms = 0;
    unsigned tail_ms = 0;
    char *full_uri = shazam_session_signature_uri(session, 0u, &full_ms);
    char *tail_uri = shazam_session_signature_uri(session, 3000u, &tail_ms);
    CHECK(full_uri != NULL && tail_uri != NULL);
    CHECK(full_ms == 6000u);
    CHECK(tail_ms >= 2980u && tail_ms <= 3060u);
    CHECK(strlen(tail_uri) < strlen(full_uri));

    free(full_uri);
    free(tail_uri);
    shazam_session_destroy(session);
    free(pcm);
}

static void test_harsh_noise_48k_robustness(void) {
    const size_t count = SHAZAM_CAPTURE_RATE_48K * 3u;
    int16_t *pcm = malloc(count * sizeof(*pcm));
    CHECK(pcm != NULL);
    fill_pulsed_music(pcm, count, SHAZAM_CAPTURE_RATE_48K, 2400.0);

    // Add heavy 55 Hz rumble, 18 kHz out-of-band interference, and broadband noise.
    uint32_t rng = 0x12345678u;

    for (size_t i = 0; i < count; ++i) {
        double t = (double)i / (double)SHAZAM_CAPTURE_RATE_48K;
        rng = rng * 1664525u + 1013904223u;
        double noise = ((double)(int32_t)(rng >> 16) / 32768.0 - 0.5) * 1800.0;
        double rumble = 9000.0 * sin(2.0 * M_PI * 55.0 * t);
        double ultrasonic = 6000.0 * sin(2.0 * M_PI * 18000.0 * t);
        double mixed = (double)pcm[i] + rumble + ultrasonic + noise;

        if (mixed > 32767.0) {
            mixed = 32767.0;
        } else if (mixed < -32768.0) {
            mixed = -32768.0;
        }

        pcm[i] = (int16_t)mixed;
    }

    ShazamSession *session = shazam_session_create(SHAZAM_CAPTURE_RATE_48K, 2.0f);
    CHECK(session != NULL);

    shazam_session_feed(session, pcm, count);
    CHECK(shazam_session_sample_count(session) == SHAZAM_SAMPLE_RATE * 3u);
    CHECK(shazam_session_peak_count(session) > 0u);

    unsigned sample_ms = 0;
    char *uri = shazam_session_signature_uri(session, 0u, &sample_ms);
    CHECK(uri != NULL);
    CHECK(sample_ms == 3000u);

    free(uri);
    shazam_session_destroy(session);
    free(pcm);
}

static void test_tail_flush_non_mutating_and_fast_early(void) {
    // Export at 1.15 s, then keep feeding to 3.0 s and verify final signature matches
    // one-shot (proving tail-flush never mutates live streaming state).
    const size_t total = SHAZAM_SAMPLE_RATE * 3u;
    const size_t early = (SHAZAM_SAMPLE_RATE * 1150u) / 1000u;
    int16_t *pcm = malloc(total * sizeof(*pcm));
    CHECK(pcm != NULL);
    fill_pulsed_music(pcm, total, SHAZAM_SAMPLE_RATE, 6000.0);

    ShazamSession *session = shazam_session_create(SHAZAM_SAMPLE_RATE, 1.0f);
    CHECK(session != NULL);

    shazam_session_feed(session, pcm, early);
    unsigned early_ms = 0;
    char *early_uri = shazam_session_signature_uri(session, 0u, &early_ms);
    CHECK(early_uri != NULL);
    CHECK(early_ms == 1150u);

    shazam_session_feed(session, pcm + early, total - early);
    unsigned final_ms = 0;
    unsigned ref_ms = 0;
    char *final_uri = shazam_session_signature_uri(session, 0u, &final_ms);
    char *ref_uri = shazam_signature_uri(pcm, total, &ref_ms);
    CHECK(final_uri != NULL && ref_uri != NULL);
    CHECK(final_ms == ref_ms);
    CHECK(strcmp(final_uri, ref_uri) == 0);

    free(early_uri);
    free(final_uri);
    free(ref_uri);
    shazam_session_destroy(session);
    free(pcm);
}

int main(void) {
    test_rfft_matches_dft();
    test_hpf_and_decimator();
    test_time_spread_keeps_lags_independent();
    test_quiet_signal_peak_recovery();
    test_streaming_matches_oneshot();
    test_trailing_window_export();
    test_harsh_noise_48k_robustness();
    test_tail_flush_non_mutating_and_fast_early();

    return 0;
}
