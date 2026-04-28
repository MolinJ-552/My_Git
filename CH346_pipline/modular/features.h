#ifndef FEATURES_H
#define FEATURES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "app_config.h"
#include "app_types.h"

void feature_extract(const double *samples, size_t count, const app_config_t *cfg,
                     bool enable_spectrum_features, feature_vector_t *features);
double feature_compute_unbiased_skewness(const double *samples, size_t count, double mean, double sd);
double feature_compute_unbiased_excess_kurtosis(const double *samples, size_t count, double mean, double sd);

#endif
