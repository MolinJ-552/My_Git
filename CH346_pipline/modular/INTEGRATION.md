# CH346_pipline + bearing_classify Integration

## Goal

Use `bearing_classify` to train a RandomForest model, then use `CH346_pipline` to export the same feature schema on RK3588 for live or replay inference.

## Shared feature schema

Two feature schemas are supported:

### stats9

- `max`
- `min`
- `mean`
- `sd`
- `rms`
- `skewness`
- `kurtosis`
- `crest`
- `form`

`CH346_pipline` exports:

`file_index,max,min,mean,sd,rms,skewness,kurtosis,crest,form,label`

### wpt_fft

Paper-style Wavelet Packet Transform plus dominant FFT features.

`CH346_pipline` exports:

`file_index,wpt_fft_f1,...,wpt_fft_fN,label`

## 1. Build a labeled CSV from CWRU `.mat` files

Arrange the dataset as label directories, for example:

```text
CWRU/
  NORMAL/
    *.mat
  IR_007/
    *.mat
  IR_014/
    *.mat
  BALL_007/
    *.mat
  OR_007/
    *.mat
```

Generate a training CSV using the same C feature pipeline:

```bash
cd ~/CH346_pipline/modular/ml
python3 build_cwru_training_csv.py \
  --dataset-root ~/datasets/CWRU \
  --pipeline ../ch346_pipeline \
  --output-csv cwru_wpt_features.csv \
  --work-dir .. \
  --sample-rate 12000 \
  --window 1200 \
  --hop 600 \
  --feature-mode wpt \
  --wpt-levels 3 \
  --dominant-count 1
```

For a repository-style CWRU dataset like `E:\HC32F460\CWRU-dataset`, use:

```bash
python3 build_cwru_training_csv.py \
  --dataset-root /path/to/CWRU-dataset \
  --layout cwru_repo \
  --cwru-group 12k_Drive_End_Bearing_Fault_Data \
  --fault-sizes 007,014,021 \
  --max-files-per-class 2 \
  --pipeline ../ch346_pipeline \
  --output-csv cwru_wpt_features.csv \
  --work-dir .. \
  --sample-rate 12000 \
  --window 1200 \
  --hop 600 \
  --feature-mode wpt \
  --wpt-levels 3 \
  --dominant-count 1
```

This mode automatically:

1. Uses `Normal/*.mat` as `NORMAL`
2. Maps `B` to `BALL`
3. Merges `OR/@3`, `OR/@6`, and `OR/@12` into the same `OR_xxx` class

Use `--max-files-per-class 2` or `--max-files-per-class 1` for a quick smoke test before running the full dataset.

## 2. Train RandomForest from labeled CSV

Example:

```bash
cd ~/CH346_pipline/modular/ml
python3 train_random_forest.py \
  --train-csv cwru_wpt_features.csv \
  --model-out random_forest.joblib \
  --meta-out random_forest_meta.json
```

Outputs:

- `random_forest.joblib`
- `random_forest_meta.json`

## 3. Run CH346_pipline on RK3588 and export features

Example live capture:

```bash
cd ~/CH346_pipline/modular
sudo LD_LIBRARY_PATH=$HOME/CH346/dynamic ./ch346_pipeline \
  --mode live \
  --device /dev/ch34x_pis0 \
  --sample-rate 200000 \
  --feature-csv-out rf_features.csv \
  --feature-prefix live_run_01
```

If you are collecting labeled data from a known condition, add a label:

```bash
--label NORMAL
```

## 4. Run inference on exported features

One-shot:

```bash
cd ~/CH346_pipline/modular/ml
python3 infer_random_forest.py \
  --model random_forest.joblib \
  --meta random_forest_meta.json \
  --input-csv ../rf_features.csv \
  --output-csv ../rf_predictions.csv
```

Tail a growing feature file in near real time:

```bash
python3 infer_random_forest.py \
  --model random_forest.joblib \
  --meta random_forest_meta.json \
  --input-csv ../rf_features.csv \
  --output-csv ../rf_predictions.csv \
  --watch
```

## 5. Recommended workflow

1. Use `build_cwru_training_csv.py` to generate a labeled CWRU feature CSV.
2. Train the RandomForest with `train_random_forest.py`.
3. Use `CH346_pipline` live mode to export `rf_features.csv` on RK3588 with the same feature mode.
4. Use `infer_random_forest.py --watch` for live classification.
5. After you collect real labeled data, merge them into a new training CSV and retrain.

## Notes

- The current C pipeline still uses rule-based diagnosis internally.
- RandomForest inference is provided as a Python sidecar so you can deploy immediately without embedding `scikit-learn` into C.
- If you later want a pure C or ONNX deployment path, this feature schema and export flow can be reused.
