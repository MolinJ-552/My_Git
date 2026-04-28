#include <stdio.h>
#include <string.h>
#include "diagnosis.h"

void diagnosis_evaluate(const app_config_t *cfg, const feature_vector_t *features,
                        diagnosis_result_t *result)
{
    int score = 0;

    memset(result, 0, sizeof(*result));

    if (cfg->diag_mode == DIAG_MODE_OFF) {
        result->state = HEALTH_UNKNOWN;
        snprintf(result->reason, sizeof(result->reason), "diagnosis disabled");
        return;
    }

    if (cfg->diag_mode == DIAG_MODE_ML) {
        result->state = HEALTH_UNKNOWN;
        snprintf(result->reason, sizeof(result->reason),
                 "ml sidecar mode (%s): use modular/ml/infer_random_forest.py on rf_features.csv",
                 cfg->feature_schema == FEATURE_SCHEMA_WPT_FFT ? "wpt_fft" : "stats9");
        return;
    }

    if (features->rms >= cfg->rms_alarm_threshold)
        ++score;
    if (features->kurtosis >= cfg->kurtosis_alarm_threshold)
        ++score;
    if (features->band_energy[2] >= cfg->band_energy_alarm_threshold)
        ++score;

    if (score == 0) {
        result->state = HEALTH_NORMAL;
        snprintf(result->reason, sizeof(result->reason), "within configured thresholds");
    } else if (score == 1) {
        result->state = HEALTH_WARNING;
        snprintf(result->reason, sizeof(result->reason), "single rule threshold exceeded");
    } else {
        result->state = HEALTH_ALARM;
        snprintf(result->reason, sizeof(result->reason), "multiple rule thresholds exceeded");
    }
}
