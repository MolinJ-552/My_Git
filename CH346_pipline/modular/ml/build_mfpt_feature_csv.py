import argparse
import re
import subprocess
from pathlib import Path

import numpy as np
import scipy.io


def parse_args():
    parser = argparse.ArgumentParser(description="Build MFPT feature CSVs using cwru_pipeline")
    parser.add_argument("--pipeline", required=True, help="Path to cwru_pipeline executable")
    parser.add_argument("--work-dir", default=".", help="Working directory for pipeline execution")
    parser.add_argument("--sample-rate", type=int, default=97656, help="MFPT sample rate")
    parser.add_argument("--window", type=int, default=1200)
    parser.add_argument("--hop", type=int, default=600)
    parser.add_argument("--feature-mode", choices=["stats", "wpt"], default="wpt")
    parser.add_argument("--wpt-levels", type=int, default=3)
    parser.add_argument("--dominant-count", type=int, default=3)
    parser.add_argument("--float-scale", type=float, default=1000.0)
    parser.add_argument("--temp-dir", default="mfpt_build_tmp")
    parser.add_argument("--input-mat", action="append", default=[], help="Specific .mat file(s) to convert")
    parser.add_argument("--input-dir", help="Directory containing .mat files to convert")
    parser.add_argument("--output-dir", required=True, help="Directory to write *_features.csv")
    parser.add_argument("--label-mode", choices=["auto", "none"], default="auto")
    return parser.parse_args()


def sanitize_token(value):
    token = re.sub(r"[^A-Za-z0-9]+", "", value)
    return token or "sample"


def auto_label_from_name(path):
    name = path.stem.lower()
    if "baseline" in name:
        return "NORMAL"
    if "inner" in name:
        return "IR_UNKNOWN"
    if "outer" in name:
        return "OR_UNKNOWN"
    return "UNKNOWN"


def choose_signal_array(mat_dict):
    if "bearing" in mat_dict:
        bearing = np.asarray(mat_dict["bearing"])
        if bearing.dtype.names:
            for field_name in ("gs", "acc", "signal"):
                if field_name in bearing.dtype.names:
                    arr = np.asarray(bearing[field_name][0, 0]).reshape(-1)
                    if arr.size > 100:
                        return f"bearing.{field_name}", arr

    candidates = []
    for key, value in mat_dict.items():
        if key.startswith("__"):
            continue
        arr = np.asarray(value)
        if arr.ndim >= 1 and arr.size > 100:
            candidates.append((key, arr))

    if not candidates:
        raise ValueError("No usable numeric arrays found")

    candidates.sort(key=lambda item: item[1].size, reverse=True)
    return candidates[0]


def load_signal_as_i16(mat_path, float_scale):
    data = scipy.io.loadmat(mat_path)
    key, signal = choose_signal_array(data)
    signal = np.asarray(signal).reshape(-1)

    if np.issubdtype(signal.dtype, np.floating):
        signal = np.rint(signal * float_scale)

    signal = np.clip(signal, -32768, 32767).astype("<i2")
    return key, signal


def run_pipeline(args, input_bin, feature_csv, analysis_csv, label, prefix):
    cmd = [
        str(Path(args.pipeline)),
        "--mode",
        "cwru",
        "--input",
        str(input_bin),
        "--sample-rate",
        str(args.sample_rate),
        "--window",
        str(args.window),
        "--hop",
        str(args.hop),
        "--diag",
        "ml",
        "--feature-mode",
        args.feature_mode,
        "--feature-csv-out",
        str(feature_csv),
        "--csv-out",
        str(analysis_csv),
        "--feature-prefix",
        prefix,
        "--no-raw-out",
    ]

    if label:
        cmd.extend(["--label", label])

    if args.feature_mode == "wpt":
        cmd.extend([
            "--wpt-levels",
            str(args.wpt_levels),
            "--dominant-count",
            str(args.dominant_count),
        ])

    subprocess.run(cmd, cwd=args.work_dir, check=True)


def collect_mat_files(args):
    files = []
    for item in args.input_mat:
        files.append(Path(item))

    if args.input_dir:
        files.extend(sorted(Path(args.input_dir).glob("*.mat")))

    unique = []
    seen = set()
    for path in files:
        resolved = path.resolve()
        if resolved not in seen:
            seen.add(resolved)
            unique.append(path)
    return unique


def main():
    args = parse_args()
    mat_files = collect_mat_files(args)
    if not mat_files:
        raise ValueError("No .mat files provided")

    output_dir = Path(args.output_dir)
    output_dir.mkdir(parents=True, exist_ok=True)
    temp_dir = Path(args.work_dir).resolve() / args.temp_dir
    temp_dir.mkdir(parents=True, exist_ok=True)

    for index, mat_path in enumerate(mat_files, start=1):
        if not mat_path.exists():
            raise FileNotFoundError(mat_path)

        label = auto_label_from_name(mat_path) if args.label_mode == "auto" else ""
        prefix = f"{sanitize_token(mat_path.stem)}{index:04d}"
        input_bin = temp_dir / f"{prefix}.bin"
        temp_feature_csv = temp_dir / f"{prefix}_features.csv"
        analysis_csv = temp_dir / f"{prefix}_analysis.csv"
        final_feature_csv = output_dir / f"{prefix}_features.csv"

        signal_key, signal_i16 = load_signal_as_i16(mat_path, args.float_scale)
        input_bin.write_bytes(signal_i16.tobytes())

        run_pipeline(args, input_bin, temp_feature_csv, analysis_csv, label, prefix)
        final_feature_csv.write_text(temp_feature_csv.read_text(encoding="utf-8"), encoding="utf-8")
        print(f"processed {mat_path} key={signal_key} -> {final_feature_csv}")


if __name__ == "__main__":
    main()
