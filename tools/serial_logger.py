#!/usr/bin/env python3
"""Simpan telemetri dari ESP32 base ke satu file CSV per sesi."""

from __future__ import annotations

import argparse
import csv
import json
import sys
import threading
from datetime import datetime, timezone
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

try:
    import serial
    from serial.tools import list_ports
except ImportError:
    print("PySerial belum terpasang. Jalankan: python -m pip install pyserial", file=sys.stderr)
    raise SystemExit(1)


MAP_VIEWER_PATH = Path(__file__).parent / "map_viewer.html"
MAX_HISTORY_ROWS = 5000

history_lock = threading.Lock()
# Keyed by "node_id:sequence" supaya gampang di-cap ke MAX_HISTORY_ROWS terlama.
history: dict[str, dict[str, str]] = {}


class MapRequestHandler(BaseHTTPRequestHandler):
    def log_message(self, format: str, *args: object) -> None:  # noqa: A002
        pass  # jangan bikin log HTTP bercampur dengan log serial di terminal

    def do_GET(self) -> None:  # noqa: N802
        if self.path in ("/", "/index.html", "/map_viewer.html"):
            self._serve_file(MAP_VIEWER_PATH, "text/html; charset=utf-8")
        elif self.path == "/data.json":
            with history_lock:
                payload = json.dumps(list(history.values())).encode("utf-8")
            self.send_response(200)
            self.send_header("Content-Type", "application/json; charset=utf-8")
            self.send_header("Cache-Control", "no-store")
            self.send_header("Content-Length", str(len(payload)))
            self.end_headers()
            self.wfile.write(payload)
        else:
            self.send_error(404)

    def _serve_file(self, path: Path, content_type: str) -> None:
        try:
            data = path.read_bytes()
        except OSError:
            self.send_error(404, f"{path.name} tidak ditemukan")
            return
        self.send_response(200)
        self.send_header("Content-Type", content_type)
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)


def start_web_server(port: int) -> None:
    server = ThreadingHTTPServer(("127.0.0.1", port), MapRequestHandler)
    thread = threading.Thread(target=server.serve_forever, daemon=True)
    thread.start()
    print(f"Peta live: http://127.0.0.1:{port}/  (buka di browser, otomatis update sendiri)\n")


def record_history(row: dict[str, str]) -> None:
    key = f"{row['node_id']}:{row['sequence']}"
    with history_lock:
        history[key] = dict(row)
        while len(history) > MAX_HISTORY_ROWS:
            oldest_key = next(iter(history))
            del history[oldest_key]


FIELDNAMES = [
    "pc_received_utc",
    "mode",
    "sequence",
    "node_id",
    "node_name",
    "route",
    "relay_hops",
    "tracker_uptime_ms",
    "base_received_uptime_ms",
    "inter_arrival_ms",
    "gps_flags",
    "gps_utc",
    "latitude",
    "longitude",
    "altitude_m",
    "speed_kph",
    "satellites",
    "hdop",
    "rssi_dbm",
    "missing_since_previous",
    "total_missing",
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
    if len(parts) != 19:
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
            "missing_since_previous": values[16],
            "total_missing": values[17],
        }
    )
    return row


def write_row(writer: csv.DictWriter, output_file, row: dict[str, str]) -> None:
    writer.writerow(row)
    output_file.flush()
    record_history(row)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", help="Contoh: COM5. Otomatis jika hanya ada satu port.")
    parser.add_argument("--baud", type=int, default=115200)
    parser.add_argument("--output", type=Path, help="Lokasi file CSV keluaran.")
    parser.add_argument(
        "--web-port",
        type=int,
        default=8765,
        help="Port untuk peta live (http://127.0.0.1:PORT/). 0 untuk mematikan web server.",
    )
    parser.add_argument(
        "--mode",
        choices=["optimized", "real"],
        default="optimized",
        help=(
            "Tier firmware base yang sedang disambung: 'optimized' (fire-and-forget, "
            "default) atau 'real' (ACK+RTT). Dipakai peta live untuk membedakan gaya "
            "tampilan titik - lihat README."
        ),
    )
    args = parser.parse_args()

    port = select_port(args.port)
    output_path = args.output or Path("data") / datetime.now().strftime(
        "lora_log_%Y%m%d_%H%M%S.csv"
    )
    output_path.parent.mkdir(parents=True, exist_ok=True)

    last_base_uptime_ms: dict[int, int] = {}
    print(f"Membuka {port} @ {args.baud} baud")
    print(f"Menyimpan ke: {output_path.resolve()}")
    print(f"Mode: {args.mode} (ganti dengan --mode optimized|real kalau salah)")
    if args.web_port:
        start_web_server(args.web_port)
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

                if not raw.startswith("CSV_DATA,"):
                    continue

                row = parse_data(next(csv.reader([raw])))
                if row is None:
                    continue
                row["mode"] = args.mode

                sequence = int(row["sequence"])
                node_id = int(row["node_id"])

                base_uptime_ms = int(row["base_received_uptime_ms"])
                previous_uptime_ms = last_base_uptime_ms.get(node_id)
                inter_arrival_ms = (
                    base_uptime_ms - previous_uptime_ms
                    if previous_uptime_ms is not None
                    else None
                )
                last_base_uptime_ms[node_id] = base_uptime_ms
                row["inter_arrival_ms"] = (
                    "" if inter_arrival_ms is None else str(inter_arrival_ms)
                )

                print(
                    f"{row['node_name']} #{sequence} | "
                    f"Jalur {row['route']} | "
                    f"GPS {row['latitude']}, {row['longitude']} | "
                    f"RSSI {row['rssi_dbm']} dBm | "
                    f"Jarak antar-paket {inter_arrival_ms if inter_arrival_ms is not None else '-'} ms"
                )
                write_row(writer, output_file, row)

        except KeyboardInterrupt:
            print("\nMenghentikan logger...")

    print(f"Data aman tersimpan di {output_path.resolve()}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
