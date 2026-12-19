"""Receive newline-delimited LD2410C hex frames over TCP and save hourly CSVs."""

from __future__ import annotations

import argparse
import csv
from datetime import datetime
from pathlib import Path
import re
import socket
import sys
import time


ROTATE_SECONDS = 60 * 60
MAX_LINE_BYTES = 4096
RECV_TIMEOUT_SECONDS = 10  # the radar sends about 10 frames/s; silence means a dead link
LINE_PATTERN = re.compile(r"(\d+),(\d+),([01]),([0-9A-F]{2}(?: [0-9A-F]{2})*)")


def safe_filename_part(value: str) -> str:
    cleaned = re.sub(r"[^A-Za-z0-9가-힣._-]+", "_", value.strip()).strip("._-")
    if not cleaned:
        raise argparse.ArgumentTypeError("must contain at least one filename-safe character")
    return cleaned


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="Receive LD2410C frames from the ESP32 TCP server.")
    parser.add_argument("scenario", type=safe_filename_part, help="scenario name, e.g. bed_empty")
    parser.add_argument("subject_id", type=safe_filename_part, help="anonymous participant ID, e.g. P01")
    parser.add_argument("--host", required=True, help="ESP32 IP address, shown in its USB boot log")
    parser.add_argument("--port", type=int, default=5000, help="ESP32 TCP port (default: 5000)")
    parser.add_argument("--output-dir", type=Path, default=Path("data/raw"), help="CSV output root")
    return parser.parse_args()


def connect_forever(host: str, port: int) -> socket.socket:
    while True:
        try:
            connection = socket.create_connection((host, port), timeout=5)
            connection.settimeout(RECV_TIMEOUT_SECONDS)
            print(f"Connected to ESP32 TCP server at {host}:{port}")
            return connection
        except OSError as exc:
            print(f"Cannot connect to {host}:{port} ({exc}); retrying in 2 seconds", file=sys.stderr)
            time.sleep(2)


def open_csv(session_dir: Path, scenario: str, subject_id: str):
    started_at = datetime.now().astimezone()
    filename = f"{started_at:%Y-%m-%d_%H-%M-%S}_{scenario}_{subject_id}.csv"
    file_obj = (session_dir / filename).open("x", newline="", encoding="utf-8-sig")
    writer = csv.writer(file_obj)
    writer.writerow(("timestamp", "raw_hex", "seq", "esp_ms", "out"))
    file_obj.flush()
    print(f"Writing {session_dir / filename}")
    return file_obj, writer


def main() -> int:
    args = parse_args()
    session_started = datetime.now().astimezone()
    session_dir = args.output_dir / f"{session_started:%Y-%m-%d_%H-%M-%S}_{args.scenario}_{args.subject_id}"

    connection = None
    csv_file = None
    buffer = bytearray()
    last_seq = None
    try:
        connection = connect_forever(args.host, args.port)
        session_dir.mkdir(parents=True, exist_ok=False)
        csv_file, writer = open_csv(session_dir, args.scenario, args.subject_id)
        segment_started = time.monotonic()

        while True:
            try:
                chunk = connection.recv(4096)
            except OSError as exc:
                print(f"TCP connection lost ({exc}); reconnecting", file=sys.stderr)
                connection.close()
                connection = None
                buffer.clear()
                connection = connect_forever(args.host, args.port)
                continue

            if not chunk:
                print("ESP32 closed the TCP connection; reconnecting", file=sys.stderr)
                connection.close()
                connection = None
                if buffer:
                    print("Discarded an incomplete line at disconnect", file=sys.stderr)
                    buffer.clear()
                connection = connect_forever(args.host, args.port)
                continue

            buffer.extend(chunk)
            if len(buffer) > MAX_LINE_BYTES and b"\n" not in buffer:
                print("Oversized line without newline; discarding buffered bytes", file=sys.stderr)
                buffer.clear()
                continue

            while b"\n" in buffer:
                raw_line, _, remainder = buffer.partition(b"\n")
                buffer = bytearray(remainder)
                text = raw_line.decode("ascii", errors="replace").strip()
                match = LINE_PATTERN.fullmatch(text)
                if match is None:
                    print(f"Skipped malformed line: {text[:80]!r}", file=sys.stderr)
                    continue
                seq, esp_ms, out, raw_hex = int(match[1]), int(match[2]), int(match[3]), match[4]
                if last_seq is not None and seq < last_seq:
                    print("ESP32 restarted (sequence reset)", file=sys.stderr)
                elif last_seq is not None and seq != last_seq + 1:
                    print(f"Missing {seq - last_seq - 1} frame(s) before seq {seq}", file=sys.stderr)
                last_seq = seq

                now_monotonic = time.monotonic()
                if now_monotonic - segment_started >= ROTATE_SECONDS:
                    csv_file.close()
                    csv_file, writer = open_csv(session_dir, args.scenario, args.subject_id)
                    segment_started = now_monotonic

                timestamp = datetime.now().astimezone().isoformat(timespec="milliseconds")
                writer.writerow((timestamp, raw_hex, seq, esp_ms, out))
                csv_file.flush()
    except KeyboardInterrupt:
        print("\nStopping TCP logger; CSV files are closed.")
    finally:
        if connection is not None:
            connection.close()
        if csv_file is not None and not csv_file.closed:
            csv_file.close()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
