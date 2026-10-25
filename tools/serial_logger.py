#!/usr/bin/env python3
"""Simpan telemetri dari ESP32 base ke satu file CSV per sesi."""

from __future__ import annotations

import argparse
import csv
import json
import math
import sys
import threading
import time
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
# Receive timestamp keeps reboots / SOS rows with repeated GPS sequence distinct.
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
    key = f"{row['node_id']}:{row.get('boot_id', '')}:{row['pc_received_utc']}"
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
    "battery_pct",
    "sos",
    "boot_id",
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
    if len(parts) < 19 or parts[0] != "CSV_DATA":
        return None

    values = parts[1:]
    try:
        for index in (0, 1, 4, 5, 6, 7, 13, 16, 17):
            if int(values[index]) < 0:
                return None
        if not 1 <= int(values[1]) <= 254 or int(values[4]) > 4 or int(values[7]) > 31:
            return None
        for index in (9, 10, 11, 12, 14, 15):
            if values[index] not in ("", "-") and not math.isfinite(float(values[index])):
                return None
        if len(values) > 18 and values[18] not in ("", "-", "255", "-1"):
            if not 0 <= float(values[18]) <= 100:
                return None
        if len(values) > 19 and values[19] not in ("0", "1"):
            return None
    except (ValueError, OverflowError):
        return None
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
            "battery_pct": values[18] if len(values) > 18 else "",
            "sos": values[19] if len(values) > 19 else "",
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
        default="real",
        help=(
            "Tier firmware base yang sedang disambung: 'optimized' (fire-and-forget, "
            "legacy) atau 'real' (GPS satu arah, ACK hanya SOS; default). Dipakai peta live untuk membedakan gaya "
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

    boot_ids: dict[int, str] = {}
    with output_path.open(
        "a", newline="", encoding="utf-8"
    ) as output_file:
        writer = csv.DictWriter(output_file, fieldnames=FIELDNAMES)
        if output_file.tell() == 0:
            writer.writeheader()
            output_file.flush()

        try:
            while True:
                try:
                    with serial.Serial(port, args.baud, timeout=1) as device:
                        last_base_uptime_ms.clear()
                        boot_ids.clear()
                        print(f"Terhubung {port}; jangan buka port ini bersamaan dengan ingest dashboard.")
                        for raw in serial_lines(device):
                            try:
                                parts = next(csv.reader([raw]))
                            except (csv.Error, StopIteration):
                                continue
                            if len(parts) == 3 and parts[0] == "CSV_BOOT":
                                try:
                                    node = int(parts[1])
                                    if 1 <= node <= 254 and int(parts[2]) > 0:
                                        boot_ids[node] = parts[2]
                                        last_base_uptime_ms.pop(node, None)
                                except ValueError:
                                    pass
                                continue
                            row = parse_data(parts)
                            if row is None:
                                continue
                            row["mode"] = args.mode
                            node_id = int(row["node_id"])
                            row["boot_id"] = boot_ids.get(node_id, "")
                            base_uptime = int(row["base_received_uptime_ms"])
                            previous = last_base_uptime_ms.get(node_id)
                            interval = None if previous is None or base_uptime < previous else base_uptime - previous
                            last_base_uptime_ms[node_id] = base_uptime
                            row["inter_arrival_ms"] = "" if interval is None else str(interval)
                            print(f"{row['node_name']} #{row['sequence']} | {row['route']} | "
                                  f"RSSI {row['rssi_dbm']} | SOS {row['sos'] or '-'}")
                            write_row(writer, output_file, row)
                except (serial.SerialException, OSError) as exc:
                    print(f"Serial terputus/tidak tersedia: {exc}. Coba lagi 2 detik...", file=sys.stderr)
                    time.sleep(2)

        except KeyboardInterrupt:
            print("\nMenghentikan logger...")

    print(f"Data aman tersimpan di {output_path.resolve()}")
    return 0


def serial_lines(device):
    """Bounded framing retains a partial line across read timeouts."""
    pending = bytearray()
    dropping = False
    while True:
        chunk = device.read(1)
        if not chunk:
            continue
        if chunk == b"\n":
            if not dropping:
                yield pending.decode("utf-8", errors="replace").strip()
            pending.clear()
            dropping = False
        elif not dropping:
            pending.extend(chunk)
            if len(pending) > 2048:
                pending.clear()
                dropping = True


if __name__ == "__main__":
    raise SystemExit(main())
