#include <string.h>
#include "app_config.h"

void app_config_init_defaults(app_config_t *cfg)
{
    cfg->input_mode = INPUT_MODE_CH346;
    cfg->diag_mode = DIAG_MODE_RULE;
    cfg->feature_schema = FEATURE_SCHEMA_STATS9;
    cfg->device_path = "/dev/ch34x_pis0";
    cfg->input_path = NULL;
    cfg->raw_output_path = "capture_raw.bin";
    cfg->result_csv_path = "analysis.csv";
    cfg->feature_csv_path = "rf_features.csv";
    cfg->feature_label = NULL;
    cfg->feature_prefix = "live";
    cfg->io_chunk_bytes = 4096;
    cfg->sample_chunk_count = 512;
    cfg->sample_buffer_capacity = 524288;
    cfg->window_size = 1024;
    cfg->hop_size = 512;
    cfg->sample_rate = 200000;
    cfg->realtime_replay = false;
    cfg->framed_input = true;
    cfg->ch346_dechunk = false;
    cfg->enable_spectrum_features = false;
    memcpy(cfg->frame_magic, "HC32ADC1", sizeof(cfg->frame_magic));
    cfg->frame_tail_magic = 0x0D0A55AAu;
    cfg->frame_alignment = 512u;
    cfg->expected_payload_bytes = 29688u;
    cfg->print_every_windows = 20u;
    cfg->wpt_level_count = 5u;
    cfg->wpt_dominant_count = 1u;
    cfg->rms_alarm_threshold = 2000.0;
    cfg->kurtosis_alarm_threshold = 5.0;
    cfg->band_energy_alarm_threshold = 1.0e8;
    cfg->save_raw_output = true;
}
