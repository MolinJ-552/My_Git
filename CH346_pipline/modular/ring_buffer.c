#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include "ring_buffer.h"

static size_t ring_index(const sample_ring_buffer_t *rb, uint64_t logical_index)
{
    return (size_t)(logical_index % rb->capacity);
}

bool sample_ring_buffer_init(sample_ring_buffer_t *rb, size_t capacity)
{
    rb->data = calloc(capacity, sizeof(int16_t));
    if (rb->data == NULL)
        return false;

    rb->capacity = capacity;
    rb->total_written = 0;
    rb->overrun_count = 0;
    pthread_mutex_init(&rb->mutex, NULL);
    pthread_cond_init(&rb->cond, NULL);
    return true;
}

void sample_ring_buffer_deinit(sample_ring_buffer_t *rb)
{
    free(rb->data);
    rb->data = NULL;
    pthread_mutex_destroy(&rb->mutex);
    pthread_cond_destroy(&rb->cond);
}

bool sample_ring_buffer_write(sample_ring_buffer_t *rb, const int16_t *samples, size_t count)
{
    size_t i;

    pthread_mutex_lock(&rb->mutex);
    for (i = 0; i < count; ++i) {
        rb->data[ring_index(rb, rb->total_written)] = samples[i];
        ++rb->total_written;
    }

    pthread_cond_broadcast(&rb->cond);
    pthread_mutex_unlock(&rb->mutex);
    return true;
}

bool sample_ring_buffer_read_window(sample_ring_buffer_t *rb, uint64_t *cursor, size_t window_size,
                                    size_t hop_size, int16_t *out_window, volatile sig_atomic_t *running)
{
    size_t i;

    pthread_mutex_lock(&rb->mutex);
    while (*running) {
        uint64_t oldest_available = (rb->total_written > rb->capacity) ? (rb->total_written - rb->capacity) : 0;
        if (*cursor < oldest_available) {
            *cursor = oldest_available;
            ++rb->overrun_count;
        }
        if (rb->total_written >= *cursor + window_size)
            break;
        pthread_cond_wait(&rb->cond, &rb->mutex);
    }

    if (!*running) {
        pthread_mutex_unlock(&rb->mutex);
        return false;
    }

    for (i = 0; i < window_size; ++i)
        out_window[i] = rb->data[ring_index(rb, *cursor + i)];

    *cursor += hop_size;
    pthread_mutex_unlock(&rb->mutex);
    return true;
}
