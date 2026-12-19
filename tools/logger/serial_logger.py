"""Capture ESP-IDF monitor lines and save them as hourly CSV files."""

from __future__ import annotations

import argparse
import csv
from datetime import datetime
from pathlib import Path
import re
import sys
import time

import serial


BAUD_RATE = 115200
ROTATE_SECONDS = 60 * 60


def safe_filename_part(value: str) -> str:
    """Keep scenario and subject values safe for Windows filenames."""
    cleaned = re.sub(r"[^A-Za-z0-9가-힣._-]+", "_", value.strip()).strip("._-")
    if not cleaned:
        raise argparse.ArgumentTypeError("must contain at least one filename-safe character")
    return cleaned


def open_csv(output_dir: Path, scenario: str, subject: str, started_at: datetime):
    filename = f"{started_at:%Y-%m-%d_%H-%M-%S}_{scenario}_{subject}.csv"
    file_obj = (output_dir / filename).open("x", newline="", encoding="utf-8-sig")
    writer = csv.writer(file_obj)
    writer.writerow(("timestamp", "raw_hex"))
    file_obj.flush()
    return file_obj, writer, filename


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="Log ESP-IDF serial output to hourly CSV files.")
    parser.add_argument("scenario", type=safe_filename_part, help="scenario name, e.g. empty_room")
    parser.add_argument("subject_id", type=safe_filename_part, help="participant ID, e.g. P01")
    parser.add_argument("--port", default="COM3", help="serial port (default: COM3)")
    parser.add_argument("--output-dir", type=Path, default=Path("data/raw"), help="CSV output root")
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    session_started = datetime.now().astimezone()
    session_dir = args.output_dir / f"{session_started:%Y-%m-%d_%H-%M-%S}_{args.scenario}_{args.subject_id}"
    session_dir.mkdir(parents=True, exist_ok=False)

    try:
        port = serial.Serial(args.port, BAUD_RATE, timeout=0.25)
    except serial.SerialException as exc:
        print(f"Could not open {args.port}: {exc}", file=sys.stderr)
        return 2

    csv_file = None
    try:
        segment_started = time.monotonic()
        csv_file, writer, filename = open_csv(session_dir, args.scenario, args.subject_id, datetime.now().astimezone())
        print(f"Logging {args.port} at {BAUD_RATE} baud to {session_dir / filename}")

        while True:
            line = port.readline()
            now_monotonic = time.monotonic()
            if now_monotonic - segment_started >= ROTATE_SECONDS:
                csv_file.close()
                csv_file, writer, filename = open_csv(session_dir, args.scenario, args.subject_id, datetime.now().astimezone())
                segment_started = now_monotonic
                print(f"Rotated to {session_dir / filename}")

            if not line:
                continue

            timestamp = datetime.now().astimezone().isoformat(timespec="milliseconds")
            raw_text = line.decode("utf-8", errors="replace").rstrip("\r\n")
            writer.writerow((timestamp, raw_text))
            csv_file.flush()
    except KeyboardInterrupt:
        print("\nStopping logger; saved CSV files are closed.")
    finally:
        port.close()
        if csv_file is not None and not csv_file.closed:
            csv_file.close()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
