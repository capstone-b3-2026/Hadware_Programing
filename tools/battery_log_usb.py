#!/usr/bin/env python3
"""Unduh CSV baterai dari flash ESP32 setelah pengujian; tidak perlu Wi-Fi."""
from __future__ import annotations

import argparse
import csv
from datetime import datetime
import io
import math
from pathlib import Path
import time
import zlib


def receive_file(lines, output, requested_id: int) -> int:
    """Ignore ordinary firmware logs; enforce ID, offset, size and final CRC32."""
    size = None
    offset = checksum = 0
    for line in lines:
        if line.startswith("BAT_LOG_ERROR,"):
            raise ValueError(line)
        if not line.startswith(("BAT_LOG_BEGIN,", "BAT_LOG_CHUNK,", "BAT_LOG_END,")):
            continue
        parts = line.split(",")
        if len(parts) < 3:
            raise ValueError("Baris protokol unduhan tidak lengkap")
        if int(parts[1]) != requested_id:
            raise ValueError("ID sesi berubah selama pengunduhan")
        if parts[0] == "BAT_LOG_BEGIN":
            if size is not None or len(parts) != 3:
                raise ValueError("Header unduhan tidak valid")
            size = int(parts[2])
            if not 0 < size <= 4 * 1024 * 1024:
                raise ValueError("Ukuran file di luar batas")
        elif parts[0] == "BAT_LOG_CHUNK":
            if size is None or len(parts) != 4 or int(parts[2]) != offset:
                raise ValueError("Urutan/offset unduhan tidak lengkap")
            raw = bytes.fromhex(parts[3])
            if not 1 <= len(raw) <= 32 or offset + len(raw) > size:
                raise ValueError("Panjang potongan unduhan tidak valid")
            output.write(raw)
            checksum = zlib.crc32(raw, checksum)
            offset += len(raw)
        else:
            if size is None or len(parts) != 4 or int(parts[2]) != size or offset != size:
                raise ValueError("Unduhan terpotong")
            if int(parts[3], 16) != checksum:
                raise ValueError("CRC32 tidak cocok; ulangi pengunduhan")
            return offset
    raise ValueError("Belum menerima akhir unduhan; file belum dinyatakan lengkap")


def summarize_bytes(raw: bytes) -> dict:
    # A power loss can leave an incomplete trailing row. Preserve the raw export.
    truncated = bool(raw) and not raw.endswith(b"\n")
    if truncated:
        raw = raw[:raw.rfind(b"\n") + 1]
    reader = csv.DictReader(io.StringIO(raw.decode("utf-8-sig")))
    required = {"elapsed_ms", "event", "role", "state", "voltage_v", "current_mA",
                "used_mAh", "charged_mAh", "gap_count"}
    if not required.issubset(reader.fieldnames or []):
        raise ValueError("Header bukan log baterai SiLacak")
    rows = list(reader)
    if not rows or rows[0]["event"] != "START":
        raise ValueError("Sesi START tidak ditemukan")
    previous = (-1, -1.0, -1.0, -1)
    for row in rows:
        if None in row or any(row.get(key) is None for key in required):
            raise ValueError("Baris CSV tidak lengkap")
        values = (int(row["elapsed_ms"]), float(row["used_mAh"]),
                  float(row["charged_mAh"]), int(row["gap_count"]))
        if any(not math.isfinite(value) or value < 0 for value in values):
            raise ValueError("Angka CSV tidak valid")
        if any(a < b for a, b in zip(values, previous)) or row["role"] != rows[0]["role"]:
            raise ValueError("Penghitung menurun atau sesi tercampur")
        previous = values
    if int(rows[0]["elapsed_ms"]) != 0 or float(rows[0]["used_mAh"]) != 0 or float(rows[0]["charged_mAh"]) != 0:
        raise ValueError("Sesi tidak dimulai dari penghitung nol")
    last = rows[-1]
    return {
        "role": last["role"], "rows": len(rows), "elapsed_s": int(last["elapsed_ms"]) / 1000,
        "used_mAh": float(last["used_mAh"]), "charged_mAh": float(last["charged_mAh"]),
        "gap_count": int(last["gap_count"]), "last_event": last["event"],
        "last_state": last["state"], "last_voltage_v": last["voltage_v"],
        "truncated_tail": truncated,
    }


def print_summary(path: Path) -> None:
    data = summarize_bytes(path.read_bytes())
    print(f"Perangkat: {data['role']} | {data['rows']} baris")
    print(f"Data tersimpan hingga: {data['elapsed_s'] / 3600:.3f} jam sejak mulai log")
    print(f"Muatan keluar tercatat: {data['used_mAh']:.4f} mAh")
    print(f"Muatan masuk tercatat: {data['charged_mAh']:.4f} mAh")
    print(f"Kondisi terakhir: {data['last_state']} | {data['last_voltage_v'] or '-'} V | {data['last_event']}")
    if data['last_event'] != 'STOP':
        print("Sesi tanpa STOP: waktu mati/tegangan cutoff persis tidak diketahui; ekor terakhir mungkin belum tersimpan.")
    if data['gap_count'] or data['truncated_tail'] or data['charged_mAh'] > 0:
        print(f"Perlu diperiksa: gap={data['gap_count']}, ekor terpotong={data['truncated_tail']}, pengisian selama uji={data['charged_mAh'] > 0}.")
    print("Hasil adalah muatan terpakai yang tercatat, belum otomatis kapasitas penuh atau kalibrasi baterai.")


def serial_lines(device, timeout: float):
    deadline = time.monotonic() + timeout
    pending = bytearray()
    while time.monotonic() < deadline:
        chunk = device.read(min(device.in_waiting or 1, 1024))
        for byte in chunk:
            if byte == 10:
                yield pending.decode("ascii", errors="replace").strip()
                pending.clear()
            else:
                pending.append(byte)
                if len(pending) > 2048:
                    raise ValueError("Baris serial terlalu panjang; periksa baud/firmware")
    raise TimeoutError("Serial timeout; tutup Serial Monitor dan periksa port serta firmware *_ina219_log")


def stop_for_download(device) -> None:
    # Auto-start firmware may be recording the NEW USB boot. Stop on this same
    # connection before reading; never reset/reopen or erase an earlier session.
    device.write(b"LOG STOP\n")
    for line in serial_lines(device, 30):
        if line.startswith("BAT_LOG_ERROR,"):
            raise ValueError(line)
        if line.startswith("BAT_LOG_STOPPED,"):
            print(line)
            return


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", help="Contoh COM6; hanya diperlukan untuk akses ESP32")
    sub = parser.add_subparsers(dest="action", required=True)
    for action in ("list", "status", "stop"):
        sub.add_parser(action)
    download = sub.add_parser("download")
    download.add_argument("--id", type=int, required=True, choices=range(1, 65), metavar="1..64")
    download.add_argument("--output", type=Path)
    summary = sub.add_parser("summary")
    summary.add_argument("file", type=Path)
    args = parser.parse_args(argv)
    if args.action == "summary":
        print_summary(args.file)
        return 0
    if not args.port:
        parser.error("Gunakan --port COMx untuk akses ESP32")
    target = partial = None
    if args.action == "download":
        target = args.output or Path("data") / f"battery_{datetime.now():%Y%m%d_%H%M%S}_{args.id:03}.csv"
        partial = target.with_suffix(target.suffix + ".part")
        if target.exists() or partial.exists():
            raise FileExistsError(f"File tujuan/.part sudah ada: {target}; pilih nama lain")
        target.parent.mkdir(parents=True, exist_ok=True)
    try:
        import serial
    except ImportError:
        parser.error("Pasang pyserial: python -m pip install -r tools/requirements.txt")
    # Set before open: avoid intentionally toggling auto-reset lines. Some USB
    # drivers can still pulse them; each boot creates a separate file.
    device = serial.Serial(port=None, baudrate=115200, timeout=0.5, write_timeout=3)
    device.dtr = False
    device.rts = False
    device.port = args.port
    device.open()
    with device:
        time.sleep(2)
        device.reset_input_buffer()
        if args.action == "download":
            stop_for_download(device)
            with partial.open("xb") as output:
                device.write(f"LOG READ {args.id}\n".encode("ascii"))
                size = receive_file(serial_lines(device, 600), output, args.id)
            partial.rename(target)
            print(f"Tersimpan: {target.resolve()} ({size} byte), ukuran dan CRC32 cocok")
            print_summary(target)
        else:
            command, done = {
                "list": ("LOG LIST", "BAT_LOG_LIST_END"),
                "status": ("LOG STATUS", "BAT_LOG_STATUS,"),
                "stop": ("LOG STOP", "BAT_LOG_STOPPED,"),
            }[args.action]
            device.write((command + "\n").encode("ascii"))
            for line in serial_lines(device, 20):
                if line.startswith("BAT_LOG_ERROR,"):
                    raise ValueError(line)
                if line.startswith("BAT_LOG_"):
                    print(line)
                if line.startswith(done):
                    break
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except (OSError, ValueError, TimeoutError) as error:
        raise SystemExit(f"Gagal: {error}. File .part, jika ada, belum merupakan unduhan lengkap.") from error
