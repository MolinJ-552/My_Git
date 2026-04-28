#ifndef PREPROCESS_H
#define PREPROCESS_H

#include <stddef.h>

void preprocess_remove_mean(const double *input, double *output, size_t count, double *mean_out);
void preprocess_apply_hann(double *samples, size_t count);

#endif
