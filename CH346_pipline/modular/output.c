#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include "output.h"

bool output_queue_init(output_queue_t *queue)
{
    queue->head = NULL;
    queue->tail = NULL;
    pthread_mutex_init(&queue->mutex, NULL);
    pthread_cond_init(&queue->cond, NULL);
    return true;
}

static output_msg_t *output_msg_new(output_msg_type_t type)
{
    output_msg_t *msg = calloc(1, sizeof(*msg));
    if (msg != NULL)
        msg->type = type;
    return msg;
}

void output_queue_deinit(output_queue_t *queue)
{
    output_msg_t *msg;

    while ((msg = queue->head) != NULL) {
        queue->head = msg->next;
        output_queue_free_msg(msg);
    }

    pthread_mutex_destroy(&queue->mutex);
    pthread_cond_destroy(&queue->cond);
}

static bool output_queue_push(output_queue_t *queue, output_msg_t *msg)
{
    pthread_mutex_lock(&queue->mutex);
    if (queue->tail != NULL)
        queue->tail->next = msg;
    else
        queue->head = msg;
    queue->tail = msg;
    pthread_cond_signal(&queue->cond);
    pthread_mutex_unlock(&queue->mutex);
    return true;
}

bool output_queue_push_raw(output_queue_t *queue, const uint8_t *data, size_t len)
{
    output_msg_t *msg = output_msg_new(OUTPUT_MSG_RAW_BYTES);
    if (msg == NULL)
        return false;

    msg->payload.raw.data = malloc(len);
    if (msg->payload.raw.data == NULL) {
        free(msg);
        return false;
    }
    memcpy(msg->payload.raw.data, data, len);
    msg->payload.raw.len = len;
    return output_queue_push(queue, msg);
}

bool output_queue_push_analysis(output_queue_t *queue, const analysis_record_t *record)
{
    output_msg_t *msg = output_msg_new(OUTPUT_MSG_ANALYSIS);
    if (msg == NULL)
        return false;

    msg->payload.analysis = *record;
    return output_queue_push(queue, msg);
}

bool output_queue_push_stop(output_queue_t *queue)
{
    output_msg_t *msg = output_msg_new(OUTPUT_MSG_STOP);
    if (msg == NULL)
        return false;
    return output_queue_push(queue, msg);
}

output_msg_t *output_queue_pop(output_queue_t *queue, volatile sig_atomic_t *running)
{
    output_msg_t *msg;

    pthread_mutex_lock(&queue->mutex);
    while (*running && queue->head == NULL)
        pthread_cond_wait(&queue->cond, &queue->mutex);

    msg = queue->head;
    if (msg != NULL) {
        queue->head = msg->next;
        if (queue->head == NULL)
            queue->tail = NULL;
    }
    pthread_mutex_unlock(&queue->mutex);
    return msg;
}

void output_queue_free_msg(output_msg_t *msg)
{
    if (msg == NULL)
        return;
    if (msg->type == OUTPUT_MSG_RAW_BYTES)
        free(msg->payload.raw.data);
    free(msg);
}

void output_write_csv_header(FILE *fp)
{
    fprintf(fp,
            "window_index,start_sample,timestamp_us,max,min,mean,sd,rms,skewness,kurtosis,crest,form,peak,peak_to_peak,stddev,crest_factor,dominant_freq,dominant_magnitude,band_energy_1,band_energy_2,band_energy_3,state,reason\n");
}

void output_write_csv_record(FILE *fp, const analysis_record_t *record)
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

void output_write_feature_csv_header(FILE *fp, const app_config_t *cfg)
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

void output_write_feature_csv_record(FILE *fp, const analysis_record_t *record,
                                     const char *prefix, const char *label,
                                     const app_config_t *cfg)
{
    if (cfg->feature_schema == FEATURE_SCHEMA_WPT_FFT) {
        size_t expected_count = ((size_t)1u << cfg->wpt_level_count) * (size_t)cfg->wpt_dominant_count;
        size_t i;

        fprintf(fp, "%s_%llu",
                prefix != NULL ? prefix : "run",
                (unsigned long long)record->window_index);
        for (i = 0; i < expected_count; ++i) {
            double value = (i < record->features.wpt_fft_feature_count) ?
                           record->features.wpt_fft_features[i] : 0.0;
            fprintf(fp, ",%.6f", value);
        }
        fprintf(fp, ",%s\n", label != NULL ? label : "");
        return;
    }

    fprintf(fp,
            "%s_%llu,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%s\n",
            prefix != NULL ? prefix : "run",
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
            label != NULL ? label : "");
}
