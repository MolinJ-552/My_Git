#define _DEFAULT_SOURCE
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "features.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define DB4_FILTER_LEN 8

typedef struct {
    double *data;
    size_t length;
} wavelet_node_t;

static const double db4_lowpass[DB4_FILTER_LEN] = {
    -0.010597401785069032,
    0.0328830116668852,
    0.030841381835560764,
    -0.18703481171888114,
    -0.027983769416859854,
    0.6308807679298587,
    0.7148465705529154,
    0.2303778133088965,
};

static const double db4_highpass[DB4_FILTER_LEN] = {
    -0.2303778133088965,
    0.7148465705529154,
    -0.6308807679298587,
    -0.027983769416859854,
    0.18703481171888114,
    0.030841381835560764,
    -0.0328830116668852,
    -0.010597401785069032,
};

static size_t next_power_of_two(size_t value)
{
    size_t power = 1;

    while (power < value)
        power <<= 1;
    return power;
}

static size_t reverse_bits(size_t value, unsigned int bits)
{
    size_t reversed = 0;
    unsigned int i;

    for (i = 0; i < bits; ++i) {
        reversed = (reversed << 1) | (value & 1u);
        value >>= 1;
    }
    return reversed;
}

static bool fft_inplace(double *real, double *imag, size_t n)
{
    unsigned int bits = 0;
    size_t i;

    if (n == 0 || (n & (n - 1u)) != 0)
        return false;

    while ((1u << bits) < n)
        ++bits;

    for (i = 0; i < n; ++i) {
        size_t j = reverse_bits(i, bits);
        if (j > i) {
            double tmp;

            tmp = real[i];
            real[i] = real[j];
            real[j] = tmp;

            tmp = imag[i];
            imag[i] = imag[j];
            imag[j] = tmp;
        }
    }

    {
        size_t len;

        for (len = 2; len <= n; len <<= 1) {
            double angle = -2.0 * M_PI / (double)len;
            double wlen_cos = cos(angle);
            double wlen_sin = sin(angle);
            size_t start;

            for (start = 0; start < n; start += len) {
                double w_cos = 1.0;
                double w_sin = 0.0;
                size_t half = len >> 1;
                size_t j;

                for (j = 0; j < half; ++j) {
                    size_t even = start + j;
                    size_t odd = even + half;
                    double odd_real = real[odd] * w_cos - imag[odd] * w_sin;
                    double odd_imag = real[odd] * w_sin + imag[odd] * w_cos;
                    double next_w_cos = w_cos * wlen_cos - w_sin * wlen_sin;
                    double next_w_sin = w_cos * wlen_sin + w_sin * wlen_cos;

                    real[odd] = real[even] - odd_real;
                    imag[odd] = imag[even] - odd_imag;
                    real[even] += odd_real;
                    imag[even] += odd_imag;

                    w_cos = next_w_cos;
                    w_sin = next_w_sin;
                }
            }
        }
    }

    return true;
}

static bool compute_fft_magnitudes(const double *samples, size_t count, double **magnitudes_out,
                                   size_t *fft_size_out)
{
    double *real;
    double *imag;
    double *magnitudes;
    size_t fft_size;
    size_t i;

    if (count == 0)
        return false;

    fft_size = next_power_of_two(count);
    real = calloc(fft_size, sizeof(double));
    imag = calloc(fft_size, sizeof(double));
    magnitudes = calloc(fft_size / 2, sizeof(double));
    if (real == NULL || imag == NULL || magnitudes == NULL) {
        free(real);
        free(imag);
        free(magnitudes);
        return false;
    }

    memcpy(real, samples, count * sizeof(double));
    if (!fft_inplace(real, imag, fft_size)) {
        free(real);
        free(imag);
        free(magnitudes);
        return false;
    }

    for (i = 0; i < fft_size / 2; ++i)
        magnitudes[i] = (2.0 / (double)fft_size) * hypot(real[i], imag[i]);

    free(real);
    free(imag);
    *magnitudes_out = magnitudes;
    *fft_size_out = fft_size;
    return true;
}

static void wavelet_packet_split(const double *input, size_t input_len,
                                 const double *lowpass, const double *highpass,
                                 double **approx_out, size_t *approx_len_out,
                                 double **detail_out, size_t *detail_len_out)
{
    double *approx;
    double *detail;
    size_t output_len;
    size_t i;

    output_len = (input_len + 1u) / 2u;
    approx = calloc(output_len, sizeof(double));
    detail = calloc(output_len, sizeof(double));
    if (approx == NULL || detail == NULL) {
        free(approx);
        free(detail);
        *approx_out = NULL;
        *detail_out = NULL;
        *approx_len_out = 0;
        *detail_len_out = 0;
        return;
    }

    for (i = 0; i < output_len; ++i) {
        size_t tap;
        size_t center = 2u * i;

        for (tap = 0; tap < DB4_FILTER_LEN; ++tap) {
            size_t sample_idx = (center + tap) % input_len;
            approx[i] += input[sample_idx] * lowpass[tap];
            detail[i] += input[sample_idx] * highpass[tap];
        }
    }

    *approx_out = approx;
    *detail_out = detail;
    *approx_len_out = output_len;
    *detail_len_out = output_len;
}

static void extract_top_m_dominant_features(const double *samples, size_t count, double effective_sample_rate,
                                            uint32_t dominant_count, double *output, size_t *out_count)
{
    bool *selected = NULL;
    double *magnitudes = NULL;
    size_t fft_size = 0;
    size_t available_bins;
    uint32_t picked;

    *out_count = 0;
    if (samples == NULL || count < 2 || dominant_count == 0)
        return;

    if (!compute_fft_magnitudes(samples, count, &magnitudes, &fft_size))
        return;

    available_bins = fft_size / 2;
    if (available_bins <= 1) {
        free(magnitudes);
        return;
    }

    selected = calloc(available_bins, sizeof(bool));
    if (selected == NULL) {
        free(magnitudes);
        return;
    }

    for (picked = 0; picked < dominant_count; ++picked) {
        double best_mag = -1.0;
        size_t best_idx = 0;
        size_t i;

        for (i = 1; i < available_bins; ++i) {
            if (!selected[i] && magnitudes[i] > best_mag) {
                best_mag = magnitudes[i];
                best_idx = i;
            }
        }

        if (best_mag < 0.0)
            break;

        selected[best_idx] = true;
        output[*out_count] = best_mag * (((double)best_idx * effective_sample_rate) / (double)fft_size);
        ++(*out_count);
    }

    free(selected);
    free(magnitudes);
}

static void extract_wpt_fft_features(const double *samples, size_t count, const app_config_t *cfg,
                                     feature_vector_t *features)
{
    wavelet_node_t *current_nodes;
    size_t current_count = 1;
    uint32_t level;
    size_t out_index = 0;

    features->wpt_fft_feature_count = 0;
    if (cfg->feature_schema != FEATURE_SCHEMA_WPT_FFT || count < 2 ||
        cfg->wpt_level_count == 0 || cfg->wpt_dominant_count == 0)
        return;

    current_nodes = calloc(1u << cfg->wpt_level_count, sizeof(*current_nodes));
    if (current_nodes == NULL)
        return;

    current_nodes[0].data = malloc(count * sizeof(double));
    if (current_nodes[0].data == NULL) {
        free(current_nodes);
        return;
    }
    memcpy(current_nodes[0].data, samples, count * sizeof(double));
    current_nodes[0].length = count;

    for (level = 0; level < cfg->wpt_level_count; ++level) {
        wavelet_node_t *next_nodes;
        size_t node_idx;

        next_nodes = calloc(current_count * 2u, sizeof(*next_nodes));
        if (next_nodes == NULL)
            break;

        for (node_idx = 0; node_idx < current_count; ++node_idx) {
            wavelet_packet_split(current_nodes[node_idx].data,
                                 current_nodes[node_idx].length,
                                 db4_lowpass,
                                 db4_highpass,
                                 &next_nodes[node_idx * 2u].data,
                                 &next_nodes[node_idx * 2u].length,
                                 &next_nodes[node_idx * 2u + 1u].data,
                                 &next_nodes[node_idx * 2u + 1u].length);
            free(current_nodes[node_idx].data);
        }

        free(current_nodes);
        current_nodes = next_nodes;
        current_count *= 2u;
    }

    {
        size_t node_idx;
        double subband_sample_rate = (double)cfg->sample_rate / (double)(1u << cfg->wpt_level_count);

        for (node_idx = 0; node_idx < current_count; ++node_idx) {
            size_t produced = 0;

            if (out_index >= WPT_FFT_FEATURE_CAPACITY)
                break;

            extract_top_m_dominant_features(current_nodes[node_idx].data,
                                            current_nodes[node_idx].length,
                                            subband_sample_rate,
                                            cfg->wpt_dominant_count,
                                            &features->wpt_fft_features[out_index],
                                            &produced);
            out_index += produced;
        }
    }

    features->wpt_fft_feature_count = out_index;

    {
        size_t node_idx;

        for (node_idx = 0; node_idx < current_count; ++node_idx)
            free(current_nodes[node_idx].data);
    }
    free(current_nodes);
}

double feature_compute_unbiased_skewness(const double *samples, size_t count, double mean, double sd)
{
    double m3 = 0.0;
    double g1;
    size_t i;

    if (count < 3 || sd <= 0.0)
        return 0.0;

    for (i = 0; i < count; ++i) {
        double d = samples[i] - mean;
        m3 += d * d * d;
    }
    m3 /= (double)count;
    g1 = m3 / (sd * sd * sd);
    return sqrt((double)count * (double)(count - 1)) / (double)(count - 2) * g1;
}

double feature_compute_unbiased_excess_kurtosis(const double *samples, size_t count, double mean, double sd)
{
    double m4 = 0.0;
    double g2;
    size_t i;

    if (count < 4 || sd <= 0.0)
        return 0.0;

    for (i = 0; i < count; ++i) {
        double d = samples[i] - mean;
        m4 += d * d * d * d;
    }
    m4 /= (double)count;
    g2 = (m4 / (sd * sd * sd * sd)) - 3.0;
    return ((double)(count - 1) / (double)((count - 2) * (count - 3))) *
           (((double)(count + 1) * g2) + 6.0);
}

void feature_extract(const double *samples, size_t count, const app_config_t *cfg,
                     bool enable_spectrum_features, feature_vector_t *features)
{
    double sum_sq = 0.0;
    double peak = 0.0;
    double min_v = samples[0];
    double max_v = samples[0];
    double sum = 0.0;
    double m2 = 0.0;
    double *magnitudes = NULL;
    double max_mag = -1.0;
    size_t max_idx = 0;
    size_t fft_size = 0;
    size_t i;
    double band_edges[FEATURE_BAND_COUNT + 1] = {0.0, 500.0, 1500.0, 3000.0};

    memset(features, 0, sizeof(*features));
    for (i = 0; i < count; ++i) {
        double x = samples[i];
        double ax = fabs(x);
        sum += x;
        sum_sq += x * x;
        if (ax > peak)
            peak = ax;
        if (x < min_v)
            min_v = x;
        if (x > max_v)
            max_v = x;
    }

    features->max = max_v;
    features->min = min_v;
    features->mean = sum / (double)count;
    features->rms = sqrt(sum_sq / (double)count);
    features->peak = peak;
    features->peak_to_peak = max_v - min_v;

    for (i = 0; i < count; ++i) {
        double d = samples[i] - features->mean;
        m2 += d * d;
    }

    features->sd = sqrt(m2 / (double)count);
    features->stddev = features->sd;
    features->skewness = feature_compute_unbiased_skewness(samples, count, features->mean, features->sd);
    features->kurtosis = feature_compute_unbiased_excess_kurtosis(samples, count, features->mean, features->sd);
    features->crest = (features->rms > 0.0) ? (features->max / features->rms) : 0.0;
    features->form = (features->mean != 0.0) ? (features->rms / features->mean) : 0.0;
    features->crest_factor = features->crest;

    if (enable_spectrum_features && compute_fft_magnitudes(samples, count, &magnitudes, &fft_size)) {
        for (i = 1; i < fft_size / 2; ++i) {
            double freq = ((double)i * cfg->sample_rate) / (double)fft_size;
            size_t band;

            if (magnitudes[i] > max_mag) {
                max_mag = magnitudes[i];
                max_idx = i;
            }

            for (band = 0; band < FEATURE_BAND_COUNT; ++band) {
                if (freq >= band_edges[band] && freq < band_edges[band + 1]) {
                    features->band_energy[band] += magnitudes[i] * magnitudes[i];
                    break;
                }
            }
        }

        features->dominant_freq = ((double)max_idx * cfg->sample_rate) / (double)fft_size;
        features->dominant_magnitude = max_mag;
        free(magnitudes);
    }

    extract_wpt_fft_features(samples, count, cfg, features);
}
