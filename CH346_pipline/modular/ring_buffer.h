#ifndef RING_BUFFER_H
#define RING_BUFFER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <signal.h>
#include <pthread.h>

typedef struct {
    int16_t *data;
    size_t capacity;
    uint64_t total_written;
    uint64_t overrun_count;
    pthread_mutex_t mutex;
    pthread_cond_t cond;
} sample_ring_buffer_t;

bool sample_ring_buffer_init(sample_ring_buffer_t *rb, size_t capacity);
void sample_ring_buffer_deinit(sample_ring_buffer_t *rb);
bool sample_ring_buffer_write(sample_ring_buffer_t *rb, const int16_t *samples, size_t count);
bool sample_ring_buffer_read_window(sample_ring_buffer_t *rb, uint64_t *cursor, size_t window_size,
                                    size_t hop_size, int16_t *out_window, volatile sig_atomic_t *running);

#endif
