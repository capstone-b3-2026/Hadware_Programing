#!/usr/bin/env python3
"""Rekam otomatis SOS fisik sampai kartu alarm manual terlihat di SiLacak."""

import argparse
import csv
from dataclasses import dataclass, field
from datetime import datetime
import json
from pathlib import Path
import statistics
import time


LIMIT_MS = 30_000
CLOCK_RTT_MS = 80


def tick():
    return time.monotonic() * 1000


def delta32(now, before):
    return (now - before + 2**31) % 2**32 - 2**31


@dataclass
class Clock:
    boot: int
    device_ms: int
    host_ms: float
    radius_ms: float
    received_ms: float

    def at(self, device_ms):
        return self.host_ms + delta32(device_ms, self.device_ms)


@dataclass
class Trial:
    boot: int
    press_ms: int
    clock: Clock
    date: str
    required_relay: int = 0
    activation_ms: int | None = None
    event_id: int | None = None
    ack_ms: int | None = None
    attempt: int = 0
    dashboard_ms: float | None = None
    dashboard_margin_ms: float | None = None
    observations: list[tuple[float, float]] = field(default_factory=list)

    @property
    def started(self):
        return self.clock.at(self.press_ms)

    def result(self, forced=None):
        if forced:
            return forced, None, None
        if self.dashboard_ms is None:
            return ("NO_ACTIVATION" if self.activation_ms is None else "NO_ALARM_30S"), None, None
        elapsed = self.dashboard_ms - self.started
        margin = self.clock.radius_ms + self.dashboard_margin_ms + 2
        if self.required_relay and self.ack_ms is None:
            return "ROUTE_NOT_CONFIRMED", round(elapsed, 1), round(margin, 1)
        if elapsed + margin <= LIMIT_MS:
            status = "PASS"
        elif elapsed - margin > LIMIT_MS:
            status = "LATE"
        else:
            status = "BORDERLINE"
        return status, round(elapsed, 1), round(margin, 1)


FIELDS = ("percobaan", "waktu_lokal", "node_id", "boot_id", "event_id", "jalur", "relay_wajib",
          "tekan_portable_ms", "aktif_portable_ms", "ack_portable_ms", "jumlah_tx",
          "tekan_ke_ack_ms", "tekan_ke_tampil_ms", "margin_jam_ms", "hasil")


def run(args):
    import serial
    from playwright.sync_api import Error, sync_playwright

    if args.output.exists():
        raise FileExistsError(f"Pilih nama baru, sudah ada {args.output}")
    args.output.parent.mkdir(parents=True, exist_ok=True)
    code = f"H{args.node:02d}"
    js = Path(__file__).with_name("sos_observe.js").read_text(encoding="utf-8")
    device = serial.Serial(port=None, baudrate=115200, timeout=0.025, write_timeout=1)
    device.dtr = device.rts = False
    device.port = args.port
    device.open()
    with device, sync_playwright() as browser_env:
        browser = browser_env.chromium.launch(channel=args.channel, headless=False)
        page = browser.new_page()
        page.add_init_script(f"{js}({json.dumps(code)})")
        page.goto(args.url, wait_until="domcontentloaded", timeout=30000)
        page.wait_for_selector(".sos-stack", state="attached", timeout=20000)
        page.bring_to_front()
        with args.output.open("x", encoding="utf-8", newline="") as stream:
            writer = csv.writer(stream)
            writer.writerow(FIELDS)
            stream.flush()
            results, measured = [], []
            trial = None
            clock = pending_ping = None
            route_policy = None
            nonce = 0
            next_sync = 0
            data = bytearray()
            armed = False
            origin = None
            last_status = ""

            def complete(forced=None):
                nonlocal trial, armed, last_status
                status, elapsed, margin = trial.result(forced)
                ack = delta32(trial.ack_ms, trial.press_ms) if trial.ack_ms is not None else None
                writer.writerow((len(results) + 1, trial.date, args.node, trial.boot, trial.event_id,
                                 args.link, trial.required_relay, trial.press_ms, trial.activation_ms, trial.ack_ms,
                                 trial.attempt, ack, elapsed, margin, status))
                stream.flush()
                results.append(status)
                if elapsed is not None and status != "ROUTE_NOT_CONFIRMED":
                    measured.append(elapsed)
                label = f"{elapsed} ms" if elapsed is not None else "waktu tampil kosong"
                print(f"Uji {len(results)}/{args.trials} | {status} | {label}", flush=True)
                trial = None
                armed = False
                last_status = ""

            try:
                while len(results) < args.trials:
                    t1 = tick()
                    if t1 >= next_sync:
                        nonce += 1
                        pending_ping = (str(nonce), t1)
                        device.write(f"TEST SYNC {nonce}\n".encode("ascii"))
                        next_sync = t1 + 1000
                    chunk = device.read(min(device.in_waiting or 1, 4096))
                    received = tick()
                    data.extend(chunk)
                    while b"\n" in data:
                        line, _, tail = data.partition(b"\n")
                        data = tail
                        record = line.decode("ascii", errors="replace").strip().split(",")
                        if len(record) == 5 and record[0] == "CSV_PORTABLE_ROUTE_POLICY":
                            _, reply, node, boot, required = record
                            if (pending_ping and reply == pending_ping[0] and int(node) == args.node):
                                route_policy = (int(boot), int(required), received)
                            continue
                        if len(record) == 5 and record[0] == "CSV_PORTABLE_CLOCK":
                            _, reply, node, boot, stamp = record
                            if not pending_ping or reply != pending_ping[0] or int(node) != args.node:
                                continue
                            sent = pending_ping[1]
                            rtt = received - sent
                            if 0 <= rtt <= CLOCK_RTT_MS and int(boot):
                                candidate = Clock(int(boot), int(stamp), (sent + received) / 2, rtt / 2, received)
                                if (clock is None or clock.boot != candidate.boot or
                                        received - clock.received_ms > 3500 or candidate.radius_ms < clock.radius_ms):
                                    clock = candidate
                            continue
                        if len(record) != 9 or record[0] != "CSV_PORTABLE_EVENT":
                            continue
                        _, kind, node, boot, stamp, press, event, attempt, active = record
                        if int(node) != args.node:
                            continue
                        boot_id, event_ms, event_id = int(boot), int(stamp), int(event)
                        if kind == "SOS_PRESS" and active == "0" and trial is None:
                            if (armed and clock and clock.boot == boot_id and press and
                                    received - clock.received_ms < 5000):
                                trial = Trial(boot_id, int(press), clock,
                                              datetime.now().astimezone().isoformat(timespec="milliseconds"),
                                              args.relay_id if args.link == "relay" else 0)
                                armed = False
                                print(f"Merekam uji {len(results) + 1}, tunggu hasil sebelum menekan lagi.", flush=True)
                            else:
                                print("Tekanan terdeteksi saat pencatat belum siap.", flush=True)
                        if trial is None or boot_id != trial.boot:
                            continue
                        if kind == "SOS_ACTIVE" and press and int(press) == trial.press_ms:
                            trial.activation_ms, trial.event_id = event_ms, event_id
                        if trial.event_id == event_id and active == "1":
                            trial.attempt = max(trial.attempt, int(attempt))
                            if kind == "SOS_ACK":
                                trial.ack_ms = event_ms

                    if len(data) > 4096:
                        data.clear()
                    before = tick()
                    browser_state = page.evaluate("window.__silacakSosSnapshot()")
                    after = tick()
                    if origin is not None and browser_state["origin"] != origin:
                        if trial:
                            complete("BROWSER_RELOADED")
                        raise ValueError("Browser dimuat ulang. Mulai file sesi baru.")
                    origin = browser_state["origin"]
                    if trial:
                        if not browser_state["ready"]:
                            complete("OBSERVER_HIDDEN")
                            continue
                        if trial.dashboard_ms is None and after - before <= CLOCK_RTT_MS:
                            offset = (before + after) / 2 - browser_state["now"]
                            trial.observations.extend((offset + stamp, (after - before) / 2)
                                                      for stamp in browser_state["events"])
                            if trial.activation_ms is not None:
                                for candidate, margin in trial.observations:
                                    if candidate >= trial.clock.at(trial.activation_ms) - CLOCK_RTT_MS:
                                        trial.dashboard_ms = candidate
                                        trial.dashboard_margin_ms = margin
                                        break
                        if (trial.dashboard_ms is not None and trial.ack_ms is not None or
                                after - trial.started >= LIMIT_MS + 1500):
                            complete()
                    else:
                        expected_relay = args.relay_id if args.link == "relay" else 0
                        policy_matches = (clock is not None and route_policy is not None and
                                          route_policy[0] == clock.boot and route_policy[1] == expected_relay and
                                          after - route_policy[2] < 5000)
                        armed = (policy_matches and clock is not None and after - clock.received_ms < 5000 and
                                 browser_state["ready"] and not browser_state["previousAlarm"])
                        status = ("SIAP menekan tombol SOS" if armed else
                                  f"Menunggu firmware dengan relay wajib={expected_relay}, sinkronisasi, dashboard, atau alarm lama ditangani")
                        if last_status != status:
                            last_status = status
                            print(status, flush=True)
            except (KeyboardInterrupt, Error, OSError, ValueError):
                if trial:
                    complete("INTERRUPTED")
                raise
            finally:
                if results:
                    passed = results.count("PASS")
                    print(f"Lulus {passed}/{len(results)} ({passed / len(results):.1%}).")
                    if measured:
                        print(f"Rata-rata {statistics.mean(measured):.1f} ms untuk {len(measured)} alarm terukur.")
                print(f"CSV {args.output.resolve()}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", required=True, help="Port USB portable, bukan base")
    parser.add_argument("--url", default="http://localhost:8080")
    parser.add_argument("--channel", default="msedge")
    parser.add_argument("--node", type=int, default=1)
    parser.add_argument("--trials", type=int, default=20)
    parser.add_argument("--link", default="relay", choices=("langsung", "relay"))
    parser.add_argument("--relay-id", type=int, default=101, help="ID relay wajib pada firmware uji (default 101)")
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    if not 1 <= args.node <= 254 or args.trials < 1:
        parser.error("Node harus 1–254 dan trials minimal 1")
    if not 1 <= args.relay_id <= 65534:
        parser.error("Relay ID harus 1–65534")
    try:
        run(args)
    except KeyboardInterrupt:
        print("Sesi dihentikan.")
    except (OSError, ValueError, ImportError) as error:
        raise SystemExit(f"Gagal: {error}") from error


if __name__ == "__main__":
    main()
