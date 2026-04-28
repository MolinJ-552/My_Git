#ifndef INPUT_SOURCE_H
#define INPUT_SOURCE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>
#include "app_config.h"

typedef struct input_source input_source_t;

struct input_source {
    input_mode_t mode;
    bool emits_samples;
    void *impl;
    bool (*open)(input_source_t *source, const app_config_t *cfg);
    ssize_t (*read_bytes)(input_source_t *source, uint8_t *buffer, size_t max_bytes);
    ssize_t (*read_samples)(input_source_t *source, int16_t *buffer, size_t max_samples);
    void (*close)(input_source_t *source);
};

bool input_source_init(input_source_t *source, input_mode_t mode);
void input_source_cleanup(input_source_t *source);

#endif
