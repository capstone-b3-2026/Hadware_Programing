#!/usr/bin/env python3
"""Baca hasil uji daya relay, catat kondisi lapangan, dan ekspor jejak radio."""

import argparse
import csv
from datetime import datetime
import io
import json
from pathlib import Path

from battery_log_usb import summarize_bytes


MODES = ("RX", "FORWARD", "BATTERY", "SOLAR")


def summary(path):
    raw = path.read_bytes()
    base = summarize_bytes(raw)
    complete = raw if raw.endswith(b"\n") else raw[:raw.rfind(b"\n") + 1]
    rows = list(csv.DictReader(io.StringIO(complete.decode("utf-8-sig"))))
    mode = rows[0].get("scenario")
    relay_id = rows[0].get("relay_id")
    if mode not in MODES or not relay_id:
        raise ValueError("Gunakan CSV dari varian relay_power_*")
    if any(row.get("scenario") != mode or row.get("relay_id") != relay_id for row in rows):
        raise ValueError("Satu file harus berisi satu skenario dan satu relay")
    last = rows[-1]
    duration_ms = int(last["elapsed_ms"])

    def number(column):
        return float(last[column]) if last[column] else None

    def energy(prefix):
        covered = int(last[f"{prefix}_covered_ms"])
        if covered > duration_ms:
            raise ValueError(f"Cakupan waktu {prefix} melampaui durasi sesi")
        out_wh, in_wh = number(f"{prefix}_out_wh"), number(f"{prefix}_in_wh")
        result = {
            "samples": int(last[f"{prefix}_samples"]),
            "breaks": int(last[f"{prefix}_breaks"]),
            "covered_s": covered / 1000,
            "coverage_pct": round(covered / duration_ms * 100, 2) if duration_ms else None,
            "out_wh": out_wh,
            "in_wh": in_wh,
            "mean_net_mw": round((out_wh - in_wh) * 3.6e9 / covered, 2) if covered else None,
        }
        for key in ("first_v", "last_v", "min_v", "max_v", "mean_v", "mean_ma"):
            result[key] = number(f"{prefix}_{key}")
        return result

    tx_gps = int(last["forward_gps_queued"])
    rx_gps = int(last["rx_gps"])
    wait = int(last["gps_queue_wait_sum_ms"])
    return {
        "scenario": mode,
        "relay_id": int(relay_id),
        "logger": base,
        "battery": energy("batt"),
        "mppt_load": {**energy("load"), "last_state": last["load_state"]}
        if mode in ("FORWARD", "SOLAR") else None,
        "radio": {
            **{key: int(last[key]) for key in (
                "rx_valid", "rx_gps", "forward_queued", "forward_gps_queued", "own_tx_queued",
                "rx_rejected", "queue_overflow", "bad_frames", "tx_errors", "trace_lost",
                "aux_observed_ms", "aux_low_ms", "aux_transitions", "aux_gap_count",
            )},
            "rx_gps_per_min": round(rx_gps * 60000 / duration_ms, 2) if duration_ms else None,
            "forward_gps_queued_per_min": round(tx_gps * 60000 / duration_ms, 2) if duration_ms else None,
            "gps_queue_mean_ms": round(wait / tx_gps, 2) if tx_gps else None,
            "gps_queue_max_ms": int(last["gps_queue_wait_max_ms"]) if tx_gps else None,
        },
    }


NOTE_FIELDS = ("time_iso", "scenario", "relay_id", "session_id", "phase",
               "temp_c", "temp_at", "weather", "notes")


def note(args):
    exists = args.file.exists() and args.file.stat().st_size > 0
    if exists:
        with args.file.open(encoding="utf-8", newline="") as stream:
            if tuple(next(csv.reader(stream), [])) != NOTE_FIELDS:
                raise ValueError("Header tujuan berbeda. Gunakan file catatan uji tersendiri.")
    args.file.parent.mkdir(parents=True, exist_ok=True)
    with args.file.open("a", newline="", encoding="utf-8") as stream:
        writer = csv.writer(stream)
        if not exists:
            writer.writerow(NOTE_FIELDS)
        writer.writerow((datetime.now().astimezone().isoformat(timespec="seconds"), args.scenario,
                         args.relay_id, args.session_id, args.phase, args.temp_c,
                         args.temp_at, args.weather, args.notes))


TRACE_FIELDS = ("stage", "relay_ms", "relay_id", "packet_type", "node_id", "boot_id",
                "sequence", "event_id", "attempt", "rssi_dbm", "queue_ms", "aux_level",
                "seen_via_relay_at_base")


def records(path, prefix):
    with path.open(encoding="utf-8", errors="replace") as stream:
        for line in stream:
            start = line.find(prefix + ",")
            if start != -1:
                yield line[start:].strip().split(",")[1:]


def trace(source, dest, base_log):
    base_seen = set()
    if base_log:
        for record in records(base_log, "CSV_LINK"):
            if len(record) >= 3:
                for hop in record[3:]:
                    if hop.startswith("R") and ":" in hop:
                        base_seen.add((*record[:3], hop[1:].split(":")[0]))
    rows = []
    for event in records(source, "CSV_RELAY_POWER_PACKET"):
        if len(event) != 11 or event[0] not in ("RX_DECODED", "TX_UART_QUEUED"):
            raise ValueError("Baris radio paket rusak")
        stage, _, relay_id, packet_type, node_id, boot_id, seq, *_ = event
        matched = ""
        if stage == "TX_UART_QUEUED":
            event[9] = ""  # TX does not measure receive RSSI
            if packet_type == "1" and base_log:
                matched = int((node_id, boot_id, seq, relay_id) in base_seen)
        else:
            event[10] = ""  # packet has not entered the relay queue yet
        rows.append((*event, "", matched))
    for event in records(source, "CSV_RELAY_POWER_AUX"):
        if len(event) != 3 or event[2] not in ("0", "1"):
            raise ValueError("Baris status AUX rusak")
        rows.append(("AUX_LEVEL", *event[:2], *[""] * 8, event[2], ""))
    if not rows:
        raise ValueError("Jejak kosong. Gunakan tangkapan serial mode FORWARD.")
    rows.sort(key=lambda row: int(row[1]))
    dest.parent.mkdir(parents=True, exist_ok=True)
    with dest.open("x", newline="", encoding="utf-8") as stream:
        writer = csv.writer(stream)
        writer.writerow(TRACE_FIELDS)
        writer.writerows(rows)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)
    inspect = sub.add_parser("summary")
    inspect.add_argument("file", type=Path)
    observations = sub.add_parser("note")
    observations.add_argument("file", type=Path)
    observations.add_argument("--scenario", required=True, choices=MODES)
    observations.add_argument("--relay-id", type=int, required=True)
    observations.add_argument("--session-id", type=int, required=True)
    observations.add_argument("--phase", choices=("start", "observation", "end"), required=True)
    observations.add_argument("--temp-c", type=float)
    observations.add_argument("--temp-at", default="")
    observations.add_argument("--weather", default="")
    observations.add_argument("--notes", default="")
    extract = sub.add_parser("trace")
    extract.add_argument("serial_log", type=Path)
    extract.add_argument("--output", required=True, type=Path)
    extract.add_argument("--base-log", type=Path)
    args = parser.parse_args()
    if args.command == "summary":
        print(json.dumps(summary(args.file), indent=2, allow_nan=False))
    elif args.command == "note":
        note(args)
        print(f"Catatan tersimpan di {args.file.resolve()}")
    else:
        trace(args.serial_log, args.output, args.base_log)
        print(f"Jejak tersimpan di {args.output.resolve()}")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError) as error:
        raise SystemExit(f"Gagal: {error}") from error
