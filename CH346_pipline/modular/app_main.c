#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <sys/time.h>
#include <pthread.h>

#include "app_config.h"
#include "app_types.h"
#include "input_source.h"
#include "ch346_chunk_parser.h"
#include "frame_parser.h"
#include "ring_buffer.h"
#include "preprocess.h"
#include "features.h"
#include "diagnosis.h"
#include "output.h"

typedef struct {
    app_config_t cfg;
    input_source_t input;
    ch346_chunk_parser_t chunk_parser;
    frame_parser_t parser;
    sample_ring_buffer_t ring;
    output_queue_t output_queue;
    volatile sig_atomic_t running;
    pthread_t input_thread;
    pthread_t analysis_thread;
    pthread_t storage_thread;
    bool input_thread_created;
    bool analysis_thread_created;
    bool storage_thread_created;
    uint64_t total_input_samples;
    bool has_last_frame_no;
    uint32_t last_frame_no;
    uint64_t missing_frames;
} app_context_t;

static app_context_t *g_app;

static uint64_t now_us(void)
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (uint64_t)tv.tv_sec * 1000000ULL + (uint64_t)tv.tv_usec;
}

static void on_parsed_frame(const parsed_frame_t *frame, void *user_data)
{
    app_context_t *app = user_data;

    if (app->has_last_frame_no) {
        uint32_t expected = app->last_frame_no + 1u;
        if (frame->header.frame_no != expected) {
            if (frame->header.frame_no > expected) {
                uint32_t gap = frame->header.frame_no - expected;
                app->missing_frames += gap;
                printf("frame sequence gap: prev=%u current=%u missing=%u\n",
                       app->last_frame_no,
                       frame->header.frame_no,
                       gap);
            } else {
                printf("frame sequence rollback: prev=%u current=%u\n",
                       app->last_frame_no,
                       frame->header.frame_no);
            }
        }
    }

    app->last_frame_no = frame->header.frame_no;
    app->has_last_frame_no = true;
    sample_ring_buffer_write(&app->ring, frame->samples, frame->sample_count);
    app->total_input_samples += frame->sample_count;
}

static bool on_dechunked_bytes(const uint8_t *data, size_t len, void *user_data)
{
    app_context_t *app = user_data;

    return frame_parser_consume(&app->parser, data, len, on_parsed_frame, app);
}

static void *input_thread_main(void *arg)
{
    app_context_t *app = arg;

    if (app->input.emits_samples) {
        int16_t *samples = malloc(app->cfg.sample_chunk_count * sizeof(int16_t));
        if (samples == NULL)
            return NULL;

        while (app->running) {
            ssize_t count = app->input.read_samples(&app->input, samples, app->cfg.sample_chunk_count);
            if (count < 0) {
                app->running = 0;
                break;
            }
            if (count == 0)
                break;

            if (app->cfg.diag_mode != DIAG_MODE_OFF)
                sample_ring_buffer_write(&app->ring, samples, (size_t)count);
            app->total_input_samples += (uint64_t)count;
            if (app->cfg.save_raw_output) {
                output_queue_push_raw(&app->output_queue, (const uint8_t *)samples,
                                      (size_t)count * sizeof(int16_t));
            }
        }
        free(samples);
    } else {
        uint8_t *buffer = malloc(app->cfg.io_chunk_bytes);
        if (buffer == NULL)
            return NULL;

        while (app->running) {
            ssize_t count = app->input.read_bytes(&app->input, buffer, app->cfg.io_chunk_bytes);
            if (count < 0) {
                app->running = 0;
                break;
            }
            if (count == 0)
                continue;

            if (app->cfg.save_raw_output)
                output_queue_push_raw(&app->output_queue, buffer, (size_t)count);
            if (app->cfg.framed_input) {
                if (app->cfg.ch346_dechunk) {
                    if (!ch346_chunk_parser_consume(&app->chunk_parser,
                                                    buffer,
                                                    (size_t)count,
                                                    on_dechunked_bytes,
                                                    app)) {
                        app->running = 0;
                        break;
                    }
                } else {
                    if (!frame_parser_consume(&app->parser, buffer, (size_t)count, on_parsed_frame, app)) {
                        app->running = 0;
                        break;
                    }
                }
            }
        }
        free(buffer);
    }

    app->running = 0;
    pthread_cond_broadcast(&app->ring.cond);
    output_queue_push_stop(&app->output_queue);
    return NULL;
}

static void *analysis_thread_main(void *arg)
{
    app_context_t *app = arg;
    int16_t *window_i16 = malloc(app->cfg.window_size * sizeof(int16_t));
    double *window = malloc(app->cfg.window_size * sizeof(double));
    double *processed = malloc(app->cfg.window_size * sizeof(double));
    uint64_t cursor = 0;
    uint64_t window_index = 0;

    if (window_i16 == NULL || window == NULL || processed == NULL) {
        free(window_i16);
        free(window);
        free(processed);
        return NULL;
    }

    while (sample_ring_buffer_read_window(&app->ring, &cursor, app->cfg.window_size,
                                          app->cfg.hop_size, window_i16, &app->running)) {
        analysis_record_t record;
        double mean;
        size_t i;

        for (i = 0; i < app->cfg.window_size; ++i)
            window[i] = (double)window_i16[i];

        preprocess_remove_mean(window, processed, app->cfg.window_size, &mean);
        preprocess_apply_hann(processed, app->cfg.window_size);
        feature_extract(app->cfg.enable_spectrum_features ? processed : window,
                        app->cfg.window_size,
                        &app->cfg,
                        app->cfg.enable_spectrum_features,
                        &record.features);
        diagnosis_evaluate(&app->cfg, &record.features, &record.diagnosis);

        record.window_index = window_index++;
        record.start_sample = cursor - app->cfg.hop_size;
        record.timestamp_us = now_us();

        output_queue_push_analysis(&app->output_queue, &record);
        if ((app->cfg.print_every_windows != 0u) &&
            ((record.window_index % app->cfg.print_every_windows) == 0u)) {
            printf("window=%llu rms=%.2f kurtosis=%.2f dominant_freq=%.2f state=%d\n",
                   (unsigned long long)record.window_index,
                   record.features.rms,
                   record.features.kurtosis,
                   record.features.dominant_freq,
                   record.diagnosis.state);
        }
    }

    free(window_i16);
    free(window);
    free(processed);
    return NULL;
}

static void *storage_thread_main(void *arg)
{
    app_context_t *app = arg;
    FILE *raw_fp = NULL;
    FILE *csv_fp = NULL;
    FILE *feature_fp = NULL;

    if (app->cfg.save_raw_output)
        raw_fp = fopen(app->cfg.raw_output_path, "ab");
    if (app->cfg.diag_mode != DIAG_MODE_OFF) {
        csv_fp = fopen(app->cfg.result_csv_path, "w");
        feature_fp = fopen(app->cfg.feature_csv_path, "w");
    }

    if ((app->cfg.save_raw_output && raw_fp == NULL) ||
        (app->cfg.diag_mode != DIAG_MODE_OFF && (csv_fp == NULL || feature_fp == NULL))) {
        perror("open output file failed");
        if (raw_fp != NULL)
            fclose(raw_fp);
        if (csv_fp != NULL)
            fclose(csv_fp);
        if (feature_fp != NULL)
            fclose(feature_fp);
        app->running = 0;
        return NULL;
    }

    if (app->cfg.diag_mode != DIAG_MODE_OFF) {
        output_write_csv_header(csv_fp);
        output_write_feature_csv_header(feature_fp, &app->cfg);
    }
    while (1) {
        output_msg_t *msg = output_queue_pop(&app->output_queue, &app->running);
        if (msg == NULL) {
            if (!app->running)
                break;
            continue;
        }

        if (msg->type == OUTPUT_MSG_STOP) {
            output_queue_free_msg(msg);
            break;
        }

        if (msg->type == OUTPUT_MSG_RAW_BYTES) {
            if (raw_fp != NULL)
                fwrite(msg->payload.raw.data, 1, msg->payload.raw.len, raw_fp);
        } else if (msg->type == OUTPUT_MSG_ANALYSIS) {
            if (app->cfg.diag_mode != DIAG_MODE_OFF) {
                output_write_csv_record(csv_fp, &msg->payload.analysis);
                output_write_feature_csv_record(feature_fp,
                                                &msg->payload.analysis,
                                                app->cfg.feature_prefix,
                                                app->cfg.feature_label,
                                                &app->cfg);
            }
        }

        output_queue_free_msg(msg);
    }

    if (raw_fp != NULL)
        fflush(raw_fp);
    if (csv_fp != NULL)
        fflush(csv_fp);
    if (feature_fp != NULL)
        fflush(feature_fp);
    if (raw_fp != NULL)
        fclose(raw_fp);
    if (csv_fp != NULL)
        fclose(csv_fp);
    if (feature_fp != NULL)
        fclose(feature_fp);
    return NULL;
}

static void app_signal_handler(int signo)
{
    (void)signo;
    if (g_app != NULL) {
        g_app->running = 0;
        pthread_cond_broadcast(&g_app->ring.cond);
        output_queue_push_stop(&g_app->output_queue);
    }
}

static void usage(const char *prog)
{
    printf("Usage:\n");
    printf("  %s --mode live --device /dev/ch34x_pis0\n", prog);
    printf("  %s --mode replay --input framed_capture.bin\n", prog);
    printf("  %s --mode cwru --input cwru_samples_i16.bin [--realtime]\n", prog);
    printf("  Optional: --feature-csv-out rf_features.csv --label NORMAL --feature-prefix run1\n");
    printf("  Optional: --diag off|rule|ml\n");
    printf("  Optional: --ch346-dechunk\n");
    printf("  Optional: --feature-mode stats|wpt --wpt-levels 5 --dominant-count 1 --no-raw-out\n");
}

static bool parse_args(int argc, char **argv, app_config_t *cfg)
{
    int i;

    for (i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--mode") == 0 && i + 1 < argc) {
            ++i;
            if (strcmp(argv[i], "live") == 0)
                cfg->input_mode = INPUT_MODE_CH346;
            else if (strcmp(argv[i], "replay") == 0)
                cfg->input_mode = INPUT_MODE_FILE;
            else if (strcmp(argv[i], "cwru") == 0)
                cfg->input_mode = INPUT_MODE_CWRU_REPLAY;
            else
                return false;
        } else if (strcmp(argv[i], "--device") == 0 && i + 1 < argc) {
            cfg->device_path = argv[++i];
        } else if (strcmp(argv[i], "--input") == 0 && i + 1 < argc) {
            cfg->input_path = argv[++i];
        } else if (strcmp(argv[i], "--raw-out") == 0 && i + 1 < argc) {
            cfg->raw_output_path = argv[++i];
        } else if (strcmp(argv[i], "--csv-out") == 0 && i + 1 < argc) {
            cfg->result_csv_path = argv[++i];
        } else if (strcmp(argv[i], "--feature-csv-out") == 0 && i + 1 < argc) {
            cfg->feature_csv_path = argv[++i];
        } else if (strcmp(argv[i], "--label") == 0 && i + 1 < argc) {
            cfg->feature_label = argv[++i];
        } else if (strcmp(argv[i], "--feature-prefix") == 0 && i + 1 < argc) {
            cfg->feature_prefix = argv[++i];
        } else if (strcmp(argv[i], "--sample-rate") == 0 && i + 1 < argc) {
            cfg->sample_rate = (uint32_t)strtoul(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--window") == 0 && i + 1 < argc) {
            cfg->window_size = (size_t)strtoul(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--hop") == 0 && i + 1 < argc) {
            cfg->hop_size = (size_t)strtoul(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--realtime") == 0) {
            cfg->realtime_replay = true;
        } else if (strcmp(argv[i], "--diag") == 0 && i + 1 < argc) {
            ++i;
            if (strcmp(argv[i], "off") == 0)
                cfg->diag_mode = DIAG_MODE_OFF;
            else if (strcmp(argv[i], "rule") == 0)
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
        } else if (strcmp(argv[i], "--ch346-dechunk") == 0) {
            cfg->ch346_dechunk = true;
        } else if (strcmp(argv[i], "--no-raw-out") == 0) {
            cfg->save_raw_output = false;
        } else {
            return false;
        }
    }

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

    if (cfg->input_mode != INPUT_MODE_CH346 && cfg->input_path == NULL)
        return false;
    return true;
}

int main(int argc, char **argv)
{
    app_context_t app;
    memset(&app, 0, sizeof(app));
    app_config_init_defaults(&app.cfg);

    if (!parse_args(argc, argv, &app.cfg)) {
        usage(argv[0]);
        return 1;
    }

    if (app.cfg.input_mode == INPUT_MODE_CWRU_REPLAY)
        app.cfg.framed_input = false;

    g_app = &app;
    app.running = 1;
    signal(SIGINT, app_signal_handler);

    if (!input_source_init(&app.input, app.cfg.input_mode)) {
        printf("input_source_init failed\n");
        return 1;
    }
    if (!app.input.open(&app.input, &app.cfg)) {
        input_source_cleanup(&app.input);
        return 1;
    }

    if (app.cfg.framed_input) {
        ch346_chunk_parser_init(&app.chunk_parser);
        if (!frame_parser_init(&app.parser,
                               app.cfg.frame_magic,
                               app.cfg.frame_tail_magic,
                               app.cfg.frame_alignment,
                               app.cfg.expected_payload_bytes,
                               app.cfg.io_chunk_bytes * 16)) {
            printf("frame_parser_init failed\n");
            input_source_cleanup(&app.input);
            return 1;
        }
    }

    if (!sample_ring_buffer_init(&app.ring, app.cfg.sample_buffer_capacity)) {
        printf("sample_ring_buffer_init failed\n");
        frame_parser_deinit(&app.parser);
        input_source_cleanup(&app.input);
        return 1;
    }
    if (!output_queue_init(&app.output_queue)) {
        printf("output_queue_init failed\n");
        sample_ring_buffer_deinit(&app.ring);
        frame_parser_deinit(&app.parser);
        input_source_cleanup(&app.input);
        return 1;
    }

    pthread_create(&app.storage_thread, NULL, storage_thread_main, &app);
    app.storage_thread_created = true;
    if (app.cfg.diag_mode != DIAG_MODE_OFF) {
        pthread_create(&app.analysis_thread, NULL, analysis_thread_main, &app);
        app.analysis_thread_created = true;
    }
    pthread_create(&app.input_thread, NULL, input_thread_main, &app);
    app.input_thread_created = true;

    if (app.input_thread_created)
        pthread_join(app.input_thread, NULL);
    app.running = 0;
    pthread_cond_broadcast(&app.ring.cond);
    output_queue_push_stop(&app.output_queue);
    if (app.analysis_thread_created)
        pthread_join(app.analysis_thread, NULL);
    if (app.storage_thread_created)
        pthread_join(app.storage_thread, NULL);

    output_queue_deinit(&app.output_queue);
    sample_ring_buffer_deinit(&app.ring);
    if (app.cfg.framed_input)
        frame_parser_deinit(&app.parser);
    input_source_cleanup(&app.input);

    printf("chunk_parser chunks=%llu invalid_headers=%llu parser good_frames=%llu bad_frames=%llu sync_losses=%llu skipped_bytes=%llu crc_errors=%llu tail_errors=%llu missing_frames=%llu total_samples=%llu overruns=%llu\n",
           (unsigned long long)app.chunk_parser.chunks_emitted,
           (unsigned long long)app.chunk_parser.invalid_headers,
           (unsigned long long)app.parser.good_frames,
           (unsigned long long)app.parser.bad_frames,
           (unsigned long long)app.parser.sync_losses,
           (unsigned long long)app.parser.skipped_bytes,
           (unsigned long long)app.parser.crc_errors,
           (unsigned long long)app.parser.tail_errors,
           (unsigned long long)app.missing_frames,
           (unsigned long long)app.total_input_samples,
           (unsigned long long)app.ring.overrun_count);
    return 0;
}
