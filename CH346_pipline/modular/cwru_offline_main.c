#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <stdbool.h>
#include <sys/time.h>

#include "app_config.h"
#include "app_types.h"
#include "preprocess.h"
#include "features.h"
#include "diagnosis.h"

static uint64_t now_us(void)
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (uint64_t)tv.tv_sec * 1000000ULL + (uint64_t)tv.tv_usec;
}

static void write_analysis_header(FILE *fp)
{
    fprintf(fp,
            "window_index,start_sample,timestamp_us,max,min,mean,sd,rms,skewness,kurtosis,crest,form,peak,peak_to_peak,stddev,crest_factor,dominant_freq,dominant_magnitude,band_energy_1,band_energy_2,band_energy_3,state,reason\n");
}

static void write_analysis_record(FILE *fp, const analysis_record_t *record)
{
    fprintf(fp,
            "%llu,%llu,%llu,"
            "%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,"
            "%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,"
            "%d,%s\n",
            (unsigned long long)record->window_index,
            (unsigned long long)record->start_sample,
            (unsigned long long)record->timestamp_us,
            record->features.max,
            record->features.min,
            record->features.mean,
            record->features.sd,
            record->features.rms,
            record->features.skewness,
            record->features.kurtosis,
            record->features.crest,
            record->features.form,
            record->features.peak,
            record->features.peak_to_peak,
            record->features.stddev,
            record->features.crest_factor,
            record->features.dominant_freq,
            record->features.dominant_magnitude,
            record->features.band_energy[0],
            record->features.band_energy[1],
            record->features.band_energy[2],
            record->diagnosis.state,
            record->diagnosis.reason);
}

static void write_feature_header(FILE *fp, const app_config_t *cfg)
{
    if (cfg->feature_schema == FEATURE_SCHEMA_WPT_FFT) {
        uint32_t feature_count = (1u << cfg->wpt_level_count) * cfg->wpt_dominant_count;
        uint32_t i;

        fprintf(fp, "file_index");
        for (i = 0; i < feature_count; ++i)
            fprintf(fp, ",wpt_fft_f%u", i + 1u);
        fprintf(fp, ",label\n");
        return;
    }

    fprintf(fp, "file_index,max,min,mean,sd,rms,skewness,kurtosis,crest,form,label\n");
}

static void write_feature_record(FILE *fp, const analysis_record_t *record,
                                 const app_config_t *cfg)
{
    const char *prefix = cfg->feature_prefix != NULL ? cfg->feature_prefix : "run";
    const char *label = cfg->feature_label != NULL ? cfg->feature_label : "";

    if (cfg->feature_schema == FEATURE_SCHEMA_WPT_FFT) {
        size_t expected_count = ((size_t)1u << cfg->wpt_level_count) * (size_t)cfg->wpt_dominant_count;
        size_t i;

        fprintf(fp, "%s_%llu", prefix, (unsigned long long)record->window_index);
        for (i = 0; i < expected_count; ++i) {
            double value = (i < record->features.wpt_fft_feature_count) ?
                           record->features.wpt_fft_features[i] : 0.0;
            fprintf(fp, ",%.6f", value);
        }
        fprintf(fp, ",%s\n", label);
        return;
    }

    fprintf(fp,
            "%s_%llu,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%s\n",
            prefix,
            (unsigned long long)record->window_index,
            record->features.max,
            record->features.min,
            record->features.mean,
            record->features.sd,
            record->features.rms,
            record->features.skewness,
            record->features.kurtosis,
            record->features.crest,
            record->features.form,
            label);
}

static void usage(const char *prog)
{
    printf("Usage: %s --input samples_i16.bin [options]\n", prog);
    printf("  --sample-rate 12000 --window 1200 --hop 600\n");
    printf("  --feature-mode stats|wpt --wpt-levels 3 --dominant-count 1\n");
    printf("  --feature-csv-out rf_features.csv --csv-out analysis.csv\n");
    printf("  --feature-prefix run1 --label NORMAL\n");
}

static bool parse_args(int argc, char **argv, app_config_t *cfg)
{
    int i;

    cfg->input_mode = INPUT_MODE_CWRU_REPLAY;
    cfg->diag_mode = DIAG_MODE_ML;

    for (i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--mode") == 0 && i + 1 < argc) {
            ++i;
            if (strcmp(argv[i], "cwru") != 0 && strcmp(argv[i], "replay") != 0)
                return false;
        } else if (strcmp(argv[i], "--input") == 0 && i + 1 < argc) {
            cfg->input_path = argv[++i];
        } else if (strcmp(argv[i], "--csv-out") == 0 && i + 1 < argc) {
            cfg->result_csv_path = argv[++i];
        } else if (strcmp(argv[i], "--feature-csv-out") == 0 && i + 1 < argc) {
            cfg->feature_csv_path = argv[++i];
        } else if (strcmp(argv[i], "--feature-prefix") == 0 && i + 1 < argc) {
            cfg->feature_prefix = argv[++i];
        } else if (strcmp(argv[i], "--label") == 0 && i + 1 < argc) {
            cfg->feature_label = argv[++i];
        } else if (strcmp(argv[i], "--sample-rate") == 0 && i + 1 < argc) {
            cfg->sample_rate = (uint32_t)strtoul(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--window") == 0 && i + 1 < argc) {
            cfg->window_size = (size_t)strtoul(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--hop") == 0 && i + 1 < argc) {
            cfg->hop_size = (size_t)strtoul(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--diag") == 0 && i + 1 < argc) {
            ++i;
            if (strcmp(argv[i], "rule") == 0)
                cfg->diag_mode = DIAG_MODE_RULE;
            else if (strcmp(argv[i], "ml") == 0)
                cfg->diag_mode = DIAG_MODE_ML;
            else
                return false;
        } else if (strcmp(argv[i], "--feature-mode") == 0 && i + 1 < argc) {
            ++i;
            if (strcmp(argv[i], "stats") == 0)
                cfg->feature_schema = FEATURE_SCHEMA_STATS9;
            else if (strcmp(argv[i], "wpt") == 0)
                cfg->feature_schema = FEATURE_SCHEMA_WPT_FFT;
            else
                return false;
        } else if (strcmp(argv[i], "--wpt-levels") == 0 && i + 1 < argc) {
            cfg->wpt_level_count = (uint32_t)strtoul(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--dominant-count") == 0 && i + 1 < argc) {
            cfg->wpt_dominant_count = (uint32_t)strtoul(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--no-raw-out") == 0) {
            cfg->save_raw_output = false;
        } else {
            return false;
        }
    }

    if (cfg->input_path == NULL)
        return false;
    if (cfg->window_size == 0 || cfg->hop_size == 0)
        return false;
    if (cfg->feature_schema == FEATURE_SCHEMA_WPT_FFT) {
        uint64_t expected;

        if (cfg->wpt_level_count == 0 || cfg->wpt_level_count > 10)
            return false;
        if (cfg->wpt_dominant_count == 0)
            return false;
        expected = ((uint64_t)1u << cfg->wpt_level_count) * (uint64_t)cfg->wpt_dominant_count;
        if (expected > WPT_FFT_FEATURE_CAPACITY)
            return false;
    }
    return true;
}

int main(int argc, char **argv)
{
    app_config_t cfg;
    FILE *input_fp;
    FILE *csv_fp;
    FILE *feature_fp;
    long file_size;
    size_t total_samples;
    int16_t *samples_i16;
    double *window;
    double *processed;
    uint64_t window_index = 0;
    size_t start;

    app_config_init_defaults(&cfg);
    if (!parse_args(argc, argv, &cfg)) {
        usage(argv[0]);
        return 1;
    }

    input_fp = fopen(cfg.input_path, "rb");
    if (input_fp == NULL) {
        perror("open input failed");
        return 1;
    }

    if (fseek(input_fp, 0, SEEK_END) != 0) {
        perror("seek input failed");
        fclose(input_fp);
        return 1;
    }
    file_size = ftell(input_fp);
    if (file_size < 0) {
        perror("tell input failed");
        fclose(input_fp);
        return 1;
    }
    rewind(input_fp);

    total_samples = (size_t)file_size / sizeof(int16_t);
    samples_i16 = malloc(total_samples * sizeof(int16_t));
    window = malloc(cfg.window_size * sizeof(double));
    processed = malloc(cfg.window_size * sizeof(double));
    csv_fp = fopen(cfg.result_csv_path, "w");
    feature_fp = fopen(cfg.feature_csv_path, "w");
    if (samples_i16 == NULL || window == NULL || processed == NULL || csv_fp == NULL || feature_fp == NULL) {
        perror("allocate/open failed");
        fclose(input_fp);
        if (csv_fp != NULL)
            fclose(csv_fp);
        if (feature_fp != NULL)
            fclose(feature_fp);
        free(samples_i16);
        free(window);
        free(processed);
        return 1;
    }

    if (fread(samples_i16, sizeof(int16_t), total_samples, input_fp) != total_samples) {
        perror("read input failed");
        fclose(input_fp);
        fclose(csv_fp);
        fclose(feature_fp);
        free(samples_i16);
        free(window);
        free(processed);
        return 1;
    }
    fclose(input_fp);

    write_analysis_header(csv_fp);
    write_feature_header(feature_fp, &cfg);

    for (start = 0; start + cfg.window_size <= total_samples; start += cfg.hop_size) {
        analysis_record_t record;
        double mean;
        size_t i;

        for (i = 0; i < cfg.window_size; ++i)
            window[i] = (double)samples_i16[start + i];

        preprocess_remove_mean(window, processed, cfg.window_size, &mean);
        preprocess_apply_hann(processed, cfg.window_size);
        feature_extract(cfg.enable_spectrum_features ? processed : window,
                        cfg.window_size,
                        &cfg,
                        cfg.enable_spectrum_features,
                        &record.features);
        diagnosis_evaluate(&cfg, &record.features, &record.diagnosis);

        record.window_index = window_index++;
        record.start_sample = start;
        record.timestamp_us = now_us();

        write_analysis_record(csv_fp, &record);
        write_feature_record(feature_fp, &record, &cfg);
    }

    fclose(csv_fp);
    fclose(feature_fp);
    free(samples_i16);
    free(window);
    free(processed);

    printf("processed %llu windows from %s\n",
           (unsigned long long)window_index,
           cfg.input_path);
    printf("analysis written to %s\n", cfg.result_csv_path);
    printf("features written to %s\n", cfg.feature_csv_path);
    return 0;
}
