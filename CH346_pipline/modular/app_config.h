#ifndef APP_CONFIG_H
#define APP_CONFIG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    INPUT_MODE_CH346 = 0,
    INPUT_MODE_FILE,
    INPUT_MODE_CWRU_REPLAY,
} input_mode_t;

typedef enum {
    DIAG_MODE_RULE = 0,
    DIAG_MODE_ML,
    DIAG_MODE_OFF,
} diag_mode_t;

typedef enum {
    FEATURE_SCHEMA_STATS9 = 0,
    FEATURE_SCHEMA_WPT_FFT,
} feature_schema_t;

typedef struct {
    input_mode_t input_mode;
    diag_mode_t diag_mode;
    feature_schema_t feature_schema;
    const char *device_path;
    const char *input_path;
    const char *raw_output_path;
    const char *result_csv_path;
    const char *feature_csv_path;
    const char *feature_label;
    const char *feature_prefix;
    size_t io_chunk_bytes;
    size_t sample_chunk_count;
    size_t sample_buffer_capacity;
    size_t window_size;
    size_t hop_size;
    uint32_t sample_rate;
    bool realtime_replay;
    bool framed_input;
    bool ch346_dechunk;
    bool enable_spectrum_features;
    uint8_t frame_magic[8];
    uint32_t frame_tail_magic;
    uint32_t frame_alignment;
    uint32_t expected_payload_bytes;
    uint32_t print_every_windows;
    uint32_t wpt_level_count;
    uint32_t wpt_dominant_count;
    double rms_alarm_threshold;
    double kurtosis_alarm_threshold;
    double band_energy_alarm_threshold;
    bool save_raw_output;
} app_config_t;

void app_config_init_defaults(app_config_t *cfg);

#endif
