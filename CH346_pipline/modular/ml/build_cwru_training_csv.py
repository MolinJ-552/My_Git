import argparse
import re
import subprocess
from pathlib import Path

import numpy as np
import scipy.io


def parse_args():
    parser = argparse.ArgumentParser(
        description="Build labeled training CSV from CWRU .mat files using ch346_pipeline"
    )
    parser.add_argument("--dataset-root", required=True, help="Root directory containing label subdirectories with .mat files")
    parser.add_argument("--pipeline", required=True, help="Path to ch346_pipeline binary")
    parser.add_argument("--output-csv", required=True, help="Merged labeled feature CSV output")
    parser.add_argument("--work-dir", default=".", help="Working directory for pipeline execution")
    parser.add_argument("--sample-rate", type=int, default=12000, help="CWRU sampling rate")
    parser.add_argument("--window", type=int, default=1200, help="Window size passed to pipeline")
    parser.add_argument("--hop", type=int, default=600, help="Hop size passed to pipeline")
    parser.add_argument("--feature-mode", choices=["stats", "wpt"], default="wpt")
    parser.add_argument("--wpt-levels", type=int, default=3)
    parser.add_argument("--dominant-count", type=int, default=1)
    parser.add_argument("--float-scale", type=float, default=1000.0, help="Scale factor used when .mat values are floating point")
    parser.add_argument("--temp-dir", default="cwru_build_tmp", help="Temporary directory for intermediate files")
    parser.add_argument(
        "--layout",
        choices=["auto", "label_dirs", "cwru_repo"],
        default="auto",
        help="Dataset layout type",
    )
    parser.add_argument(
        "--cwru-group",
        default="12k_Drive_End_Bearing_Fault_Data",
        help="CWRU repository subgroup to use when layout=cwru_repo",
    )
    parser.add_argument(
        "--fault-sizes",
        default="007,014,021",
        help="Comma-separated fault sizes to include",
    )
    parser.add_argument(
        "--max-files-per-class",
        type=int,
        default=0,
        help="Limit number of .mat files processed per class, 0 means all",
    )
    return parser.parse_args()


def find_de_key(data):
    for key in data.keys():
        if "_DE_time" in key:
            return key
    raise KeyError("No *_DE_time key found")


def sanitize_token(value):
    token = re.sub(r"[^A-Za-z0-9]+", "", value)
    return token or "sample"


def load_signal_as_i16(mat_path, float_scale):
    data = scipy.io.loadmat(mat_path)
    key = find_de_key(data)
    signal = np.asarray(data[key]).reshape(-1)

    if np.issubdtype(signal.dtype, np.floating):
        signal = np.rint(signal * float_scale)

    signal = np.clip(signal, -32768, 32767).astype("<i2")
    return signal


def iter_label_dirs(dataset_root):
    for child in sorted(Path(dataset_root).iterdir()):
        if child.is_dir():
            mats = sorted(child.glob("*.mat"))
            if mats:
                yield child.name, mats


def parse_fault_sizes(value):
    return {item.strip() for item in value.split(",") if item.strip()}


def collect_cwru_repo_groups(dataset_root, group_name, allowed_sizes):
    groups = []
    normal_dir = dataset_root / "Normal"
    group_dir = dataset_root / group_name

    if normal_dir.is_dir():
        normal_mats = sorted(normal_dir.glob("*.mat"))
        if normal_mats:
            groups.append(("NORMAL", normal_mats))

    if not group_dir.is_dir():
        raise FileNotFoundError(group_dir)

    for fault_dir_name in ("IR", "B", "OR"):
        fault_dir = group_dir / fault_dir_name
        if not fault_dir.is_dir():
            continue

        for size_dir in sorted(fault_dir.iterdir()):
            if not size_dir.is_dir() or size_dir.name not in allowed_sizes:
                continue

            mats = []
            if fault_dir_name == "OR":
                for pos_dir in sorted(size_dir.iterdir()):
                    if pos_dir.is_dir():
                        mats.extend(sorted(pos_dir.glob("*.mat")))
                mats.extend(sorted(size_dir.glob("*.mat")))
            else:
                mats = sorted(size_dir.glob("*.mat"))

            if not mats:
                continue

            prefix = "BALL" if fault_dir_name == "B" else fault_dir_name
            groups.append((f"{prefix}_{size_dir.name}", mats))

    return groups


def collect_groups(dataset_root, args):
    if args.layout == "label_dirs":
        return list(iter_label_dirs(dataset_root))

    if args.layout == "cwru_repo":
        return collect_cwru_repo_groups(dataset_root, args.cwru_group, parse_fault_sizes(args.fault_sizes))

    if (dataset_root / args.cwru_group).is_dir():
        return collect_cwru_repo_groups(dataset_root, args.cwru_group, parse_fault_sizes(args.fault_sizes))

    auto_groups = list(iter_label_dirs(dataset_root))
    if auto_groups:
        return auto_groups

    return collect_cwru_repo_groups(dataset_root, args.cwru_group, parse_fault_sizes(args.fault_sizes))


def apply_class_limit(groups, max_files_per_class):
    if max_files_per_class <= 0:
        return groups

    limited = []
    for label, mat_files in groups:
        limited.append((label, mat_files[:max_files_per_class]))
    return limited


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
        "--label",
        label,
        "--no-raw-out",
    ]

    if args.feature_mode == "wpt":
        cmd.extend([
            "--wpt-levels",
            str(args.wpt_levels),
            "--dominant-count",
            str(args.dominant_count),
        ])

    subprocess.run(cmd, cwd=args.work_dir, check=True)


def append_csv(source_csv, output_csv, write_header):
    lines = source_csv.read_text(encoding="utf-8").splitlines()
    if not lines:
        return write_header

    with output_csv.open("a", encoding="utf-8", newline="") as fp:
        if write_header:
            fp.write(lines[0] + "\n")
        for line in lines[1:]:
            if line.strip():
                fp.write(line + "\n")
    return False


def main():
    args = parse_args()
    print(
        f"layout={args.layout} cwru_group={args.cwru_group} fault_sizes={args.fault_sizes} max_files_per_class={args.max_files_per_class}"
    )
    dataset_root = Path(args.dataset_root)
    output_csv = Path(args.output_csv).resolve()
    temp_dir = Path(args.work_dir).resolve() / args.temp_dir

    if not dataset_root.exists():
        raise FileNotFoundError(dataset_root)

    temp_dir.mkdir(parents=True, exist_ok=True)
    if output_csv.exists():
        output_csv.unlink()

    header_needed = True
    total_files = 0

    groups = apply_class_limit(collect_groups(dataset_root, args), args.max_files_per_class)
    print(f"detected classes: {[label for label, _ in groups]}")

    for label, mat_files in groups:
        label_token = sanitize_token(label)

        for index, mat_path in enumerate(mat_files, start=1):
            prefix = f"{label_token}{index:04d}"
            input_bin = temp_dir / f"{prefix}.bin"
            feature_csv = temp_dir / f"{prefix}_features.csv"
            analysis_csv = temp_dir / f"{prefix}_analysis.csv"

            signal_i16 = load_signal_as_i16(mat_path, args.float_scale)
            input_bin.write_bytes(signal_i16.tobytes())

            run_pipeline(args, input_bin, feature_csv, analysis_csv, label, prefix)
            header_needed = append_csv(feature_csv, output_csv, header_needed)
            total_files += 1
            print(f"processed {mat_path} -> {feature_csv.name}")

    print(f"merged training CSV written to {output_csv}")
    print(f"processed files: {total_files}")


if __name__ == "__main__":
    main()
