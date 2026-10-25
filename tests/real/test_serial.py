"""Hardware-only tests; dashboard parser is imported READ ONLY if --dashboard is given."""
import argparse
import csv
import importlib.util
import io
from pathlib import Path
import subprocess
import sys
import unittest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import serial_logger as logger

SAMPLE = "CSV_DATA,12,1,Pendaki A,LANGSUNG,0,60000,70000,31,2026-10-25T01:02:03Z,-6.9000000,107.6000000,1234.56,2.34,7,1.25,-90,1,1"
NATIVE = None
DASHBOARD = None

class SerialTests(unittest.TestCase):
    def test_legacy_18_fields(self):
        row = logger.parse_data(next(csv.reader([SAMPLE])))
        self.assertEqual(row["sequence"], "12")
        self.assertEqual(row["battery_pct"], "")
        self.assertEqual(row["sos"], "")

    def test_optional_battery_and_sos(self):
        row = logger.parse_data(next(csv.reader([SAMPLE + ",77,1"])))
        self.assertEqual(row["battery_pct"], "77")
        self.assertEqual(row["sos"], "1")
        self.assertIsNotNone(logger.parse_data(next(csv.reader([SAMPLE + ",-,0"]))))

    def test_future_fields_ignored(self):
        row = logger.parse_data(next(csv.reader([SAMPLE + ",77,1,extra"])))
        self.assertEqual(row["sos"], "1")

    def test_malformed_rows_rejected(self):
        for bad in ("CSV_DATA,1", SAMPLE.replace(",12,1,", ",bad,1,"),
                    SAMPLE.replace(",12,1,", ",12,255,"),
                    SAMPLE.replace("-6.9000000", "nan"), SAMPLE + ",77,maybe",
                    SAMPLE + ",101,0", SAMPLE.replace("CSV_DATA", "CSV_TIMING")):
            with self.subTest(bad=bad):
                self.assertIsNone(logger.parse_data(next(csv.reader([bad]))))

    def test_history_keeps_same_sequence_across_reboot(self):
        logger.history.clear()
        row = logger.parse_data(next(csv.reader([SAMPLE])))
        row["pc_received_utc"] = "a"
        logger.record_history(row)
        row["pc_received_utc"] = "b"
        logger.record_history(row)
        self.assertEqual(len(logger.history), 2)

    def test_writer_header_has_optional_fields(self):
        output = io.StringIO()
        writer = csv.DictWriter(output, fieldnames=logger.FIELDNAMES)
        writer.writeheader()
        row = logger.parse_data(next(csv.reader([SAMPLE + ",-,1"])))
        writer.writerow(row)
        parsed = list(csv.DictReader(io.StringIO(output.getvalue())))
        self.assertEqual(parsed[0]["sos"], "1")

    def test_partial_lines_and_timeout(self):
        class Fake:
            stream = iter([b"C", b"", b"S", b"V", b"\n"])
            def read(self, _):
                return next(self.stream)
        self.assertEqual(next(logger.serial_lines(Fake())), "CSV")

    def test_overlong_line_dropped_and_resync(self):
        class Fake:
            stream = iter([b"x"] * 3000 + [b"\n", b"O", b"K", b"\n"])
            def read(self, _):
                return next(self.stream)
        self.assertEqual(next(logger.serial_lines(Fake())), "OK")

    def test_production_cpp_formatter(self):
        if NATIVE is None:
            self.skipTest("Pass --native to test actual C++ CSV formatter")
        lines = subprocess.check_output([str(NATIVE), "--csv"], text=True).splitlines()
        self.assertEqual(len(lines), 2)
        for line in lines:
            self.assertEqual(len(next(csv.reader([line]))), 21)
            self.assertIsNotNone(logger.parse_data(next(csv.reader([line]))))
        if DASHBOARD is None:
            self.skipTest("Pass --dashboard path to test SiLacak read-only contract")
        spec = importlib.util.spec_from_file_location("silacak_contract", DASHBOARD)
        module = importlib.util.module_from_spec(spec)
        sys.modules[spec.name] = module
        spec.loader.exec_module(module)
        record = module.to_record(module.parse_csv_data(lines[0]))
        self.assertEqual(record.hiker_code, "H01")
        self.assertTrue(record.sos)
        self.assertEqual(record.battery_pct, 77.0)
        self.assertTrue(record.gps_valid)
        self.assertEqual(record.lat, -6.9)
        record = module.to_record(module.parse_csv_data(lines[1]))
        self.assertFalse(record.sos)
        self.assertIsNone(record.battery_pct)
        self.assertIsNone(record.lat)
        self.assertIsNone(record.rssi_dbm)

if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--native", type=Path)
    parser.add_argument("--dashboard", type=Path)
    args, rest = parser.parse_known_args()
    NATIVE, DASHBOARD = args.native, args.dashboard
    unittest.main(argv=[sys.argv[0], *rest])
