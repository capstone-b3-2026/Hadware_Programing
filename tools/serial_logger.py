#!/usr/bin/env python3
"""Simpan telemetri dari ESP32 base ke satu file CSV per sesi."""

from __future__ import annotations

import argparse
import csv
import sys
import time
from datetime import datetime, timezone
from pathlib import Path

try:
    import serial
    from serial.tools import list_ports
except ImportError:
    print("PySerial belum terpasang. Jalankan: python -m pip install pyserial", file=sys.stderr)
    raise SystemExit(1)


FIELDNAMES = [
    "pc_received_utc",
    "sequence",
    "node_id",
    "node_name",
    "route",
    "relay_hops",
    "tracker_uptime_ms",
    "base_received_uptime_ms",
    "gps_flags",
    "gps_utc",
    "latitude",
    "longitude",
    "altitude_m",
    "speed_kph",
    "satellites",
    "hdop",
    "rssi_dbm",
    "snr_db",
    "missing_since_previous",
    "total_missing",
    "rtt_ms",
    "estimated_one_way_ms",
]


def select_port(requested: str | None) -> str:
    if requested:
        return requested

    ports = list(list_ports.comports())
    if len(ports) == 1:
        print(f"Port otomatis: {ports[0].device} ({ports[0].description})")
        return ports[0].device

    if not ports:
        raise SystemExit("Tidak ada port serial. Sambungkan ESP32 base melalui USB.")

    choices = "\n".join(f"  {p.device}: {p.description}" for p in ports)
    raise SystemExit(
        "Ada lebih dari satu port serial. Pilih dengan --port.\n" + choices
    )


def parse_data(parts: list[str]) -> dict[str, str] | None:
    if len(parts) != 20:
        return None

    values = parts[1:]
    row = dict.fromkeys(FIELDNAMES, "")
    row.update(
        {
            "pc_received_utc": datetime.now(timezone.utc).isoformat(),
            "sequence": values[0],
            "node_id": values[1],
            "node_name": values[2],
            "route": values[3],
            "relay_hops": values[4],
            "tracker_uptime_ms": values[5],
            "base_received_uptime_ms": values[6],
            "gps_flags": values[7],
            "gps_utc": "" if values[8] == "-" else values[8],
            "latitude": values[9],
            "longitude": values[10],
            "altitude_m": values[11],
            "speed_kph": values[12],
            "satellites": values[13],
            "hdop": values[14],
            "rssi_dbm": values[15],
            "snr_db": values[16],
            "missing_since_previous": values[17],
            "total_missing": values[18],
        }
    )
    return row


def write_row(writer: csv.DictWriter, output_file, row: dict[str, str]) -> None:
    writer.writerow(row)
    output_file.flush()
    print(
        f"Tersimpan {row['node_name']} paket #{row['sequence']} "
        f"| RSSI {row['rssi_dbm']} dBm "
        f"| RTT {row['rtt_ms'] or '-'} ms"
    )


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", help="Contoh: COM5. Otomatis jika hanya ada satu port.")
    parser.add_argument("--baud", type=int, default=115200)
    parser.add_argument("--output", type=Path, help="Lokasi file CSV keluaran.")
    parser.add_argument(
        "--timing-timeout",
        type=float,
        default=10.0,
        help="Detik menunggu CSV_TIMING sebelum menyimpan baris tanpa RTT.",
    )
    args = parser.parse_args()

    port = select_port(args.port)
    output_path = args.output or Path("data") / datetime.now().strftime(
        "lora_log_%Y%m%d_%H%M%S.csv"
    )
    output_path.parent.mkdir(parents=True, exist_ok=True)

    pending: dict[tuple[int, int], tuple[float, dict[str, str]]] = {}
    print(f"Membuka {port} @ {args.baud} baud")
    print(f"Menyimpan ke: {output_path.resolve()}")
    print("Tekan Ctrl+C untuk berhenti dengan aman.\n")

    with serial.Serial(port, args.baud, timeout=1) as device, output_path.open(
        "a", newline="", encoding="utf-8"
    ) as output_file:
        writer = csv.DictWriter(output_file, fieldnames=FIELDNAMES)
        if output_file.tell() == 0:
            writer.writeheader()
            output_file.flush()

        try:
            while True:
                raw = device.readline().decode("utf-8", errors="replace").strip()
                now = time.monotonic()

                if raw.startswith("CSV_DATA,"):
                    row = parse_data(next(csv.reader([raw])))
                    if row is not None:
                        sequence = int(row["sequence"])
                        node_id = int(row["node_id"])
                        key = (node_id, sequence)
                        print(
                            f"LIVE {row['node_name']} #{sequence} | "
                            f"Jalur {row['route']} | "
                            f"GPS {row['latitude']}, {row['longitude']} | "
                            f"RSSI {row['rssi_dbm']} dBm | SNR {row['snr_db']} dB"
                        )
                        if key in pending:
                            write_row(writer, output_file, pending.pop(key)[1])
                        pending[key] = (now, row)

                elif raw.startswith("CSV_TIMING,"):
                    parts = next(csv.reader([raw]))
                    if len(parts) == 6:
                        sequence = int(parts[1])
                        node_id = int(parts[2])
                        key = (node_id, sequence)
                        item = pending.pop(key, None)
                        if item is not None:
                            row = item[1]
                            row["rtt_ms"] = parts[4]
                            row["estimated_one_way_ms"] = parts[5]
                            write_row(writer, output_file, row)

                expired = [
                    key
                    for key, (created, _) in pending.items()
                    if now - created >= args.timing_timeout
                ]
                for key in expired:
                    write_row(writer, output_file, pending.pop(key)[1])

        except KeyboardInterrupt:
            print("\nMenghentikan logger...")
        finally:
            for _, row in pending.values():
                write_row(writer, output_file, row)

    print(f"Data aman tersimpan di {output_path.resolve()}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
