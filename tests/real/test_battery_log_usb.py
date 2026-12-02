import argparse
import io
from pathlib import Path
import subprocess
import sys
import unittest
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
import battery_log_usb as logger

NATIVE = None
CSV = (
    b"uptime_ms,elapsed_ms,event,role,state,voltage_v,current_mA,battery_pct,method,used_mAh,charged_mAh,gap_count\n"
    b"0,0,START,PORTABLE,WARMING_UP,,,,UNKNOWN,0.0000,0.0000,0\n"
    b"30000,30000,DATA,PORTABLE,OK,4.100,100.00,95,VOLTAGE_ESTIMATE,0.8300,0.0000,0\n"
)


def frames(raw=CSV):
    result = [f"BAT_LOG_BEGIN,1,{len(raw)}"]
    for offset in range(0, len(raw), 32):
        result.extend(["GPS_TX seq=1 valid=31", f"BAT_LOG_CHUNK,1,{offset},{raw[offset:offset + 32].hex()}"])
    return result + [f"BAT_LOG_END,1,{len(raw)},{zlib.crc32(raw):08x}"]


class BatteryLogTests(unittest.TestCase):
    def test_download_stops_auto_started_session_on_same_connection(self):
        class FakeDevice:
            pending = b"GPS_TX seq=3\nBAT_LOG_STOPPED,2,OK\n"
            written = b""
            @property
            def in_waiting(self):
                return len(self.pending)
            def read(self, count):
                result, self.pending = self.pending[:count], self.pending[count:]
                return result
            def write(self, value):
                self.written += value
        device = FakeDevice()
        logger.stop_for_download(device)
        self.assertEqual(device.written, b"LOG STOP\n")

    def test_download_exact_bytes_with_interleaved_radio_logs(self):
        output = io.BytesIO()
        self.assertEqual(logger.receive_file(frames(), output, 1), len(CSV))
        self.assertEqual(output.getvalue(), CSV)

    def test_incomplete_corrupt_and_wrong_session_downloads_rejected(self):
        correct = frames()
        bad = [correct[:-1], correct[:-1] + [f"BAT_LOG_END,1,{len(CSV)},00000000"],
               [line.replace("BAT_LOG_CHUNK,1,32,", "BAT_LOG_CHUNK,1,31,") for line in correct],
               [correct[0].replace("BEGIN,1,", "BEGIN,2,")] + correct[1:],
               ["BAT_LOG_BEGIN"], ["BAT_LOG_ERROR,NO_FILE"], correct[1:]]
        for stream in bad:
            with self.subTest(stream=stream[:2]), self.assertRaises(ValueError):
                logger.receive_file(stream, io.BytesIO(), 1)

    def test_summary_reports_last_saved_values_not_invented_cutoff(self):
        summary = logger.summarize_bytes(CSV)
        self.assertEqual(summary["used_mAh"], 0.83)
        self.assertEqual(summary["elapsed_s"], 30)
        self.assertEqual(summary["last_event"], "DATA")
        self.assertEqual(summary["gap_count"], 0)

    def test_partial_power_loss_tail_preserved_but_not_counted(self):
        summary = logger.summarize_bytes(CSV + b"31000,31000,DATA,PORTABLE,OK,4")
        self.assertTrue(summary["truncated_tail"])
        self.assertEqual(summary["used_mAh"], 0.83)

    def test_invalid_counter_reset_charge_and_gaps(self):
        with self.assertRaises(ValueError):
            logger.summarize_bytes(CSV + b"40000,40000,DATA,PORTABLE,OK,4.000,100,90,VOLTAGE_ESTIMATE,0.1000,0,0\n")
        with self.assertRaises(ValueError):
            logger.summarize_bytes(CSV.replace(b"0.8300", b"nan"))
        summary = logger.summarize_bytes(CSV + b"40000,40000,GAP,PORTABLE,IO_ERROR,,,,UNKNOWN,0.8300,0.0100,1\n")
        self.assertEqual(summary["gap_count"], 1)
        self.assertEqual(summary["charged_mAh"], 0.01)

    def test_actual_cpp_export_and_python_consumer(self):
        if NATIVE is None:
            self.skipTest("Pass --native for the actual firmware exporter")
        stream = subprocess.check_output([str(NATIVE), "--export"], text=True).splitlines()
        output = io.BytesIO()
        logger.receive_file(stream, output, 1)
        summary = logger.summarize_bytes(output.getvalue())
        self.assertEqual(summary["last_event"], "STOP")
        self.assertEqual(summary["used_mAh"], 1)
        self.assertEqual(summary["gap_count"], 0)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--native", type=Path)
    args, rest = parser.parse_known_args()
    NATIVE = args.native
    unittest.main(argv=[sys.argv[0], *rest])
