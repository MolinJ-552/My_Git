#include <stdlib.h>
#include "input_source.h"

bool input_source_init_ch346(input_source_t *source);
bool input_source_init_file(input_source_t *source);
bool input_source_init_cwru(input_source_t *source);

bool input_source_init(input_source_t *source, input_mode_t mode)
{
    source->mode = mode;
    source->emits_samples = false;
    source->impl = NULL;
    source->open = NULL;
    source->read_bytes = NULL;
    source->read_samples = NULL;
    source->close = NULL;

    switch (mode) {
    case INPUT_MODE_CH346:
        return input_source_init_ch346(source);
    case INPUT_MODE_FILE:
        return input_source_init_file(source);
    case INPUT_MODE_CWRU_REPLAY:
        return input_source_init_cwru(source);
    default:
        return false;
    }
}

void input_source_cleanup(input_source_t *source)
{
    if (source->close != NULL)
        source->close(source);
    free(source->impl);
    source->impl = NULL;
}
