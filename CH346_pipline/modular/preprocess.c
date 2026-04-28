#include <math.h>
#include "preprocess.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

void preprocess_remove_mean(const double *input, double *output, size_t count, double *mean_out)
{
    double sum = 0.0;
    size_t i;

    for (i = 0; i < count; ++i)
        sum += input[i];

    *mean_out = (count == 0) ? 0.0 : sum / (double)count;
    for (i = 0; i < count; ++i)
        output[i] = input[i] - *mean_out;
}

void preprocess_apply_hann(double *samples, size_t count)
{
    size_t i;

    if (count < 2)
        return;

    for (i = 0; i < count; ++i) {
        double w = 0.5 * (1.0 - cos((2.0 * M_PI * i) / (double)(count - 1)));
        samples[i] *= w;
    }
}
