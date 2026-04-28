#ifndef APP_TYPES_H
#define APP_TYPES_H

#include <stddef.h>
#include <stdint.h>

#define FEATURE_BAND_COUNT 3
#define WPT_FFT_FEATURE_CAPACITY 2048

typedef struct {
    double max;
    double min;
    double mean;
    double sd;
    double rms;
    double skewness;
    double peak;
    double peak_to_peak;
    double stddev;
    double kurtosis;
    double crest;
    double form;
    double crest_factor;
    double dominant_freq;
    double dominant_magnitude;
    double band_energy[FEATURE_BAND_COUNT];
    size_t wpt_fft_feature_count;
    double wpt_fft_features[WPT_FFT_FEATURE_CAPACITY];
} feature_vector_t;

typedef enum {
    HEALTH_NORMAL = 0,
    HEALTH_WARNING,
    HEALTH_ALARM,
    HEALTH_UNKNOWN,
} health_state_t;

typedef struct {
    health_state_t state;
    char reason[128];
} diagnosis_result_t;

typedef struct {
    uint64_t window_index;
    uint64_t start_sample;
    uint64_t timestamp_us;
    feature_vector_t features;
    diagnosis_result_t diagnosis;
} analysis_record_t;

#endif
