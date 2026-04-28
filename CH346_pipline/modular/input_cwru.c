#define _DEFAULT_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/time.h>
#include "input_source.h"

#ifndef O_BINARY
#define O_BINARY 0
#endif

typedef struct {
    int fd;
    uint32_t sample_rate;
    bool realtime_replay;
} cwru_input_impl_t;

static bool cwru_open_source(input_source_t *source, const app_config_t *cfg)
{
    cwru_input_impl_t *impl = source->impl;

    impl->fd = open(cfg->input_path, O_RDONLY | O_BINARY);
    if (impl->fd < 0) {
        perror("open CWRU replay file failed");
        return false;
    }
    impl->sample_rate = cfg->sample_rate;
    impl->realtime_replay = cfg->realtime_replay;
    printf("CWRU replay started from %s\n", cfg->input_path);
    printf("Expected format: little-endian int16 sample stream exported from dataset preprocessing.\n");
    return true;
}

static ssize_t cwru_read_samples(input_source_t *source, int16_t *buffer, size_t max_samples)
{
    cwru_input_impl_t *impl = source->impl;
    ssize_t ret = read(impl->fd, buffer, max_samples * sizeof(int16_t));
    size_t samples;

    if (ret <= 0)
        return ret;

    samples = (size_t)ret / sizeof(int16_t);
    if (impl->realtime_replay && impl->sample_rate != 0) {
        unsigned int sleep_us = (unsigned int)((samples * 1000000ULL) / impl->sample_rate);
        usleep(sleep_us);
    }
    return (ssize_t)samples;
}

static void cwru_close_source(input_source_t *source)
{
    cwru_input_impl_t *impl = source->impl;

    if (impl != NULL && impl->fd >= 0) {
        close(impl->fd);
        impl->fd = -1;
    }
}

bool input_source_init_cwru(input_source_t *source)
{
    cwru_input_impl_t *impl = calloc(1, sizeof(*impl));
    if (impl == NULL)
        return false;

    impl->fd = -1;
    source->impl = impl;
    source->emits_samples = true;
    source->open = cwru_open_source;
    source->read_bytes = NULL;
    source->read_samples = cwru_read_samples;
    source->close = cwru_close_source;
    return true;
}
