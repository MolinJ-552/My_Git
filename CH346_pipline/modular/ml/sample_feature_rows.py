import argparse
import csv
import random
from pathlib import Path


def parse_args():
    parser = argparse.ArgumentParser(description="Randomly sample rows from feature CSV files")
    parser.add_argument("--input-dir", required=True, help="Directory containing feature CSV files")
    parser.add_argument("--output-csv", required=True, help="Merged sampled CSV output path")
    parser.add_argument("--pattern", default="*_features.csv", help="Glob pattern for input CSV files")
    parser.add_argument("--rows-per-file", type=int, default=20, help="Rows to sample from each file")
    parser.add_argument("--max-files", type=int, default=0, help="Limit number of input files, 0 means all")
    parser.add_argument("--seed", type=int, default=42, help="Random seed")
    return parser.parse_args()


def read_csv_rows(path):
    with path.open("r", encoding="utf-8", newline="") as fp:
        reader = csv.reader(fp)
        rows = list(reader)

    if not rows:
        return None, []
    return rows[0], rows[1:]


def main():
    args = parse_args()
    rng = random.Random(args.seed)
    input_dir = Path(args.input_dir)
    output_csv = Path(args.output_csv)

    if not input_dir.exists():
        raise FileNotFoundError(input_dir)

    files = sorted(input_dir.glob(args.pattern))
    if args.max_files > 0:
        files = files[:args.max_files]
    if not files:
        raise ValueError("No matching CSV files found")

    header = None
    sampled_rows = []

    for csv_path in files:
        current_header, rows = read_csv_rows(csv_path)
        if current_header is None:
            continue

        if header is None:
            header = current_header
        elif current_header != header:
            raise ValueError(f"Header mismatch in {csv_path}")

        if not rows:
            continue

        sample_count = min(args.rows_per_file, len(rows))
        sampled = rng.sample(rows, sample_count)
        sampled_rows.extend(sampled)
        print(f"sampled {sample_count} rows from {csv_path.name}")

    if header is None:
        raise ValueError("No usable CSV headers found")

    with output_csv.open("w", encoding="utf-8", newline="") as fp:
        writer = csv.writer(fp)
        writer.writerow(header)
        writer.writerows(sampled_rows)

    print(f"wrote {len(sampled_rows)} rows to {output_csv}")


if __name__ == "__main__":
    main()
