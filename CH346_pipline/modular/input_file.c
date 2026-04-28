#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include "input_source.h"

#ifndef O_BINARY
#define O_BINARY 0
#endif

typedef struct {
    int fd;
} file_input_impl_t;

static bool file_open_source(input_source_t *source, const app_config_t *cfg)
{
    file_input_impl_t *impl = source->impl;

    impl->fd = open(cfg->input_path, O_RDONLY | O_BINARY);
    if (impl->fd < 0) {
        perror("open replay file failed");
        return false;
    }
    printf("Replay input started from %s\n", cfg->input_path);
    return true;
}

static ssize_t file_read_bytes(input_source_t *source, uint8_t *buffer, size_t max_bytes)
{
    file_input_impl_t *impl = source->impl;
    return read(impl->fd, buffer, max_bytes);
}

static void file_close_source(input_source_t *source)
{
    file_input_impl_t *impl = source->impl;

    if (impl != NULL && impl->fd >= 0) {
        close(impl->fd);
        impl->fd = -1;
    }
}

bool input_source_init_file(input_source_t *source)
{
    file_input_impl_t *impl = calloc(1, sizeof(*impl));
    if (impl == NULL)
        return false;

    impl->fd = -1;
    source->impl = impl;
    source->emits_samples = false;
    source->open = file_open_source;
    source->read_bytes = file_read_bytes;
    source->read_samples = NULL;
    source->close = file_close_source;
    return true;
}
