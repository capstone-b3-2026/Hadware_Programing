import sys
from pathlib import Path
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
from sos_capture import Clock, Trial


class RouteResultTests(unittest.TestCase):
    def trial(self, relay=101):
        trial = Trial(1, 1000, Clock(1, 1000, 1000, 2, 1000), "test", required_relay=relay)
        trial.activation_ms = 2000
        trial.dashboard_ms = 3000
        trial.dashboard_margin_ms = 2
        return trial

    def test_card_without_relay_ack_is_not_pass(self):
        self.assertEqual(self.trial().result()[0], "ROUTE_NOT_CONFIRMED")

    def test_confirmed_relay_route_can_pass(self):
        trial = self.trial()
        trial.ack_ms = 3100
        self.assertEqual(trial.result()[0], "PASS")

    def test_legacy_direct_mode_retains_behavior(self):
        self.assertEqual(self.trial(0).result()[0], "PASS")

    def test_missing_card_remains_failure_even_with_ack(self):
        trial = self.trial()
        trial.ack_ms = 3100
        trial.dashboard_ms = None
        self.assertEqual(trial.result()[0], "NO_ALARM_30S")

    def test_late_and_borderline_relay_results(self):
        trial = self.trial()
        trial.ack_ms = 3100
        trial.dashboard_ms = 31000
        self.assertEqual(trial.result()[0], "BORDERLINE")
        trial.dashboard_ms = 32000
        self.assertEqual(trial.result()[0], "LATE")


if __name__ == "__main__":
    unittest.main()
