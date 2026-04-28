#ifndef OUTPUT_H
#define OUTPUT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <signal.h>
#include <stdio.h>
#include <pthread.h>
#include "app_config.h"
#include "app_types.h"

typedef enum {
    OUTPUT_MSG_RAW_BYTES = 0,
    OUTPUT_MSG_ANALYSIS,
    OUTPUT_MSG_STOP,
} output_msg_type_t;

typedef struct output_msg {
    output_msg_type_t type;
    union {
        struct {
            uint8_t *data;
            size_t len;
        } raw;
        analysis_record_t analysis;
    } payload;
    struct output_msg *next;
} output_msg_t;

typedef struct {
    output_msg_t *head;
    output_msg_t *tail;
    pthread_mutex_t mutex;
    pthread_cond_t cond;
} output_queue_t;

bool output_queue_init(output_queue_t *queue);
void output_queue_deinit(output_queue_t *queue);
bool output_queue_push_raw(output_queue_t *queue, const uint8_t *data, size_t len);
bool output_queue_push_analysis(output_queue_t *queue, const analysis_record_t *record);
bool output_queue_push_stop(output_queue_t *queue);
output_msg_t *output_queue_pop(output_queue_t *queue, volatile sig_atomic_t *running);
void output_queue_free_msg(output_msg_t *msg);
void output_write_csv_header(FILE *fp);
void output_write_csv_record(FILE *fp, const analysis_record_t *record);
void output_write_feature_csv_header(FILE *fp, const app_config_t *cfg);
void output_write_feature_csv_record(FILE *fp, const analysis_record_t *record,
                                     const char *prefix, const char *label,
                                     const app_config_t *cfg);

#endif
