#ifndef DIAGNOSIS_H
#define DIAGNOSIS_H

#include "app_config.h"
#include "app_types.h"

void diagnosis_evaluate(const app_config_t *cfg, const feature_vector_t *features,
                        diagnosis_result_t *result);

#endif
