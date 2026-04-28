import argparse
import json
import time
from pathlib import Path

import joblib
import pandas as pd
from pandas.errors import EmptyDataError


def parse_args():
    parser = argparse.ArgumentParser(description="Run RandomForest inference on CH346_pipline feature CSV")
    parser.add_argument("--model", required=True, help="Path to random_forest.joblib")
    parser.add_argument("--meta", required=True, help="Path to random_forest_meta.json")
    parser.add_argument("--input-csv", required=True, help="Path to rf_features.csv from C pipeline")
    parser.add_argument("--output-csv", default="rf_predictions.csv", help="Prediction output CSV")
    parser.add_argument("--watch", action="store_true", help="Continuously tail growing feature CSV")
    parser.add_argument("--poll-interval", type=float, default=0.5)
    return parser.parse_args()


def predict_rows(model, meta, df):
    features = df[meta["feature_columns"]]
    probs = model.predict_proba(features)
    pred_ids = probs.argmax(axis=1)
    pred_labels = [meta["id_to_label"][str(idx)] for idx in pred_ids]
    pred_scores = probs.max(axis=1)
    result = df.copy()
    result["predicted_label"] = pred_labels
    result["predicted_score"] = pred_scores
    return result


def process_once(model, meta, input_csv, output_csv):
    try:
        df = pd.read_csv(input_csv)
    except EmptyDataError:
        print("input CSV is empty")
        return 0
    if df.empty:
        print("input CSV is empty")
        return 0
    result = predict_rows(model, meta, df)
    result.to_csv(output_csv, index=False)
    print(f"predictions written to {output_csv} ({len(result)} rows)")
    return len(result)


def process_watch(model, meta, input_csv, output_csv, poll_interval):
    processed_rows = 0
    header_written = False

    while True:
        if not input_csv.exists():
            time.sleep(poll_interval)
            continue

        try:
            df = pd.read_csv(input_csv)
        except EmptyDataError:
            time.sleep(poll_interval)
            continue
        if len(df) <= processed_rows:
            time.sleep(poll_interval)
            continue

        new_df = df.iloc[processed_rows:].copy()
        result = predict_rows(model, meta, new_df)
        result.to_csv(output_csv, mode="a", header=not header_written, index=False)
        header_written = True
        processed_rows = len(df)

        last_row = result.iloc[-1]
        print(
            f"file_index={last_row['file_index']} predicted_label={last_row['predicted_label']} predicted_score={last_row['predicted_score']:.4f}"
        )
        time.sleep(poll_interval)


def main():
    args = parse_args()
    model = joblib.load(args.model)
    meta = json.loads(Path(args.meta).read_text(encoding="utf-8"))
    input_csv = Path(args.input_csv)
    output_csv = Path(args.output_csv)

    if args.watch:
        process_watch(model, meta, input_csv, output_csv, args.poll_interval)
    else:
        process_once(model, meta, input_csv, output_csv)


if __name__ == "__main__":
    main()
