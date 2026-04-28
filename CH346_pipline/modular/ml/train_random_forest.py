import argparse
import json
from pathlib import Path

import joblib
import pandas as pd
from sklearn.ensemble import RandomForestClassifier
from sklearn.metrics import accuracy_score, classification_report
from sklearn.model_selection import train_test_split


META_COLUMNS = {"file_index", "label", "predicted_label", "predicted_score", "file_id"}


def parse_args():
    parser = argparse.ArgumentParser(description="Train RandomForest with bearing_classify-compatible features")
    parser.add_argument("--train-csv", required=True, help="Path to labeled features.csv")
    parser.add_argument("--model-out", default="random_forest.joblib", help="Output model file")
    parser.add_argument("--meta-out", default="random_forest_meta.json", help="Output metadata JSON")
    parser.add_argument("--n-estimators", type=int, default=300)
    parser.add_argument("--random-state", type=int, default=42)
    parser.add_argument("--test-size", type=float, default=0.2)
    return parser.parse_args()


def main():
    args = parse_args()
    csv_path = Path(args.train_csv)
    if not csv_path.exists():
        raise FileNotFoundError(csv_path)

    df = pd.read_csv(csv_path)
    feature_columns = [col for col in df.columns if col not in META_COLUMNS]
    missing = [col for col in ["file_index", "label"] if col not in df.columns]
    if missing:
        raise ValueError(f"Missing columns: {missing}")
    if not feature_columns:
        raise ValueError("No feature columns found in training CSV")

    df = df.dropna(subset=feature_columns + ["label"]).copy()
    df["file_id"] = df["file_index"].astype(str).apply(
        lambda x: x.rsplit("_", 1)[0] if "_" in x else x
    )

    file_labels = df.drop_duplicates("file_id").set_index("file_id")["label"]
    unique_files = file_labels.index.to_numpy()

    train_files, val_files = train_test_split(
        unique_files,
        test_size=args.test_size,
        random_state=args.random_state,
        stratify=file_labels.to_numpy(),
    )

    train_df = df[df["file_id"].isin(train_files)].copy()
    val_df = df[df["file_id"].isin(val_files)].copy()

    labels = sorted(df["label"].unique().tolist())
    label_to_id = {label: idx for idx, label in enumerate(labels)}
    id_to_label = {idx: label for label, idx in label_to_id.items()}

    X_train = train_df[feature_columns]
    y_train = train_df["label"].map(label_to_id)
    X_val = val_df[feature_columns]
    y_val = val_df["label"].map(label_to_id)

    model = RandomForestClassifier(
        n_estimators=args.n_estimators,
        random_state=args.random_state,
        n_jobs=-1,
    )
    model.fit(X_train, y_train)

    y_pred = model.predict(X_val)
    acc = accuracy_score(y_val, y_pred)
    report = classification_report(y_val, y_pred, target_names=labels, output_dict=True, zero_division=0)

    joblib.dump(model, args.model_out)
    meta = {
        "feature_schema": "wpt_fft" if feature_columns[0].startswith("wpt_fft_") else "stats9",
        "feature_count": len(feature_columns),
        "feature_columns": feature_columns,
        "labels": labels,
        "label_to_id": label_to_id,
        "id_to_label": id_to_label,
        "accuracy": acc,
        "classification_report": report,
    }
    Path(args.meta_out).write_text(json.dumps(meta, indent=2, ensure_ascii=False), encoding="utf-8")

    print(f"model saved to {args.model_out}")
    print(f"metadata saved to {args.meta_out}")
    print(f"validation accuracy: {acc:.4f}")
    print(json.dumps(report, indent=2, ensure_ascii=False))


if __name__ == "__main__":
    main()
