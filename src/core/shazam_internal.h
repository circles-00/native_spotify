#ifndef NATIVE_SHAZAM_INTERNAL_H
#define NATIVE_SHAZAM_INTERNAL_H

#include <stddef.h>
#include <stdint.h>

#define SHAZAM_FFT_SIZE 2048u
#define SHAZAM_FFT_HALF 1025u
#define SHAZAM_FFT_N_HALF 1024u
#define SHAZAM_HOP_SIZE 128u
#define SHAZAM_RING_SIZE 256u
#define SHAZAM_BAND_COUNT 4u
#define SHAZAM_FIR_TAPS 31u

typedef struct {
    float hann[SHAZAM_FFT_SIZE];
    uint16_t bitrev[SHAZAM_FFT_N_HALF];
    float tw_re[SHAZAM_FFT_N_HALF / 2];
    float tw_im[SHAZAM_FFT_N_HALF / 2];
    float unpack_cos[SHAZAM_FFT_N_HALF / 2 + 1];
    float unpack_sin[SHAZAM_FFT_N_HALF / 2 + 1];
    float fir[SHAZAM_FIR_TAPS];
    float hpf_b0;
    float hpf_b1;
    float hpf_b2;
    float hpf_a1;
    float hpf_a2;
} ShazamDspTables;

typedef struct {
    float z1;
    float z2;
} ShazamBiquad;

typedef struct {
    float ring[SHAZAM_FIR_TAPS];
    unsigned pos;
    unsigned phase;
} ShazamDecimator3;

void shazam_dsp_init_tables(ShazamDspTables *tables);
void shazam_dsp_rfft_2048(const ShazamDspTables *tables, const float *input, float *out_re, float *out_im);
void shazam_dsp_spread_time(float *ring, unsigned current, const float *spectrum);
float shazam_dsp_biquad_step(ShazamBiquad *state, const ShazamDspTables *tables, float x);
size_t shazam_dsp_decimate_3(ShazamDecimator3 *dec, const ShazamDspTables *tables, const int16_t *in_pcm,
                             size_t in_count, float *out_16k, size_t out_cap);

#endif
