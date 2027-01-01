import tempfile
import unittest
from pathlib import Path

from ibis_optimize import _observer


class IbisObserverTests(unittest.TestCase):
    def test_quiet_window_confirms_bias_after_three_windows(self):
        rows = [(10, -4, 3, 100, 200, -300)] * 10
        result = _observer(rows, list(range(10)), 0)
        self.assertEqual(result["status"], "ready")
        self.assertEqual(result["bias_internal"], [10, -4, 3])
        self.assertEqual(result["stable_run"], 3)

    def test_motion_is_hold_and_does_not_emit_bias(self):
        rows = [(10 + i * 20, -4, 3, 0, 0, 0) for i in range(10)]
        result = _observer(rows, list(range(10)), 0)
        self.assertEqual(result["status"], "hold")
        self.assertEqual(result["fallback"], "input_window_not_quiet")
        self.assertEqual(result["bias_internal"], [0, 0, 0])

    def test_non_monotonic_and_drop_fail_closed(self):
        rows = [(0, 0, 0, 0, 0, 0)] * 8
        self.assertEqual(_observer(rows, [0, 1, 1, 3, 4, 5, 6, 7], 0)["status"], "reject")
        self.assertEqual(_observer(rows, list(range(8)), 1)["fallback"], "dropped_samples")


if __name__ == "__main__":
    unittest.main()
