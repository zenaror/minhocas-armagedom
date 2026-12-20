from pathlib import Path
import runpy
import unittest

summary = runpy.run_path(str(Path(__file__).with_name('natural-summary.py')))


def row(t, frame_count, p8=None, gen=0, begin=0, end=0, active_us=0, confirmed=0):
    p8_count = frame_count if p8 is None else p8
    return dict(t_us=t, window_us=2_000_000, frames=frame_count,
                p8_frames=p8_count, trace_match=p8_count,
                fps=frame_count/2, arm_mhz=333, gxm_queue=1, errors=0,
                gpu_queue_failures=0, interval_max_us=40000,
                round_generation=gen, round_begin_us=begin, round_end_us=end,
                round_natural=int(bool(end)), active_window_us=active_us,
                active_frames=confirmed, active_p8_frames=confirmed,
                active_queued_frames=confirmed, active_peak_us=40000,
                active_over100=0, active_paused_frames=0,
                round_tail_us=20000 if end else 0)


class NaturalSummaryTest(unittest.TestCase):
    def test_exact_partial_windows_and_queue_offset(self):
        rows = [row(2_000_000, 60, 0),
                row(4_000_000, 60, gen=1, begin=2_500_000, active_us=1_500_000, confirmed=45),
                row(6_000_000, 60, gen=1, begin=2_500_000, active_us=2_000_000, confirmed=61),
                row(8_000_000, 60, gen=1, begin=2_500_000, end=6_500_000, active_us=500_000, confirmed=10),
                row(10_000_000, 60, 0, gen=1, begin=2_500_000, end=6_500_000)]
        active, tail, queued = summary['exact_round'](rows, True)
        self.assertEqual(summary['summarize'](active), (4_000_000, 500_000, 116, 40000, 0))
        self.assertEqual((tail, queued), (20000, 116))
        for field, value in [('active_window_us', 1_999_999), ('active_p8_frames', 60),
                             ('active_paused_frames', 1), ('active_queued_frames', 60),
                             ('round_generation', 2), ('gxm_queue', 0),
                             ('gpu_queue_failures', -1), ('t_us', 5_999_999)]:
            with self.subTest(field=field):
                invalid = [r.copy() for r in rows]
                invalid[2][field] = value
                with self.assertRaises(ValueError):
                    summary['exact_round'](invalid, True)
        with self.assertRaises(ValueError):
            summary['exact_round'](rows, False)

    def test_legacy_terminal_above_fifteen_fps(self):
        rows = [row(2_000_000, 2), row(4_000_000, 80), row(6_000_000, 31, 30)]
        rows.extend(row(8_000_000+2_000_000*i, 60, 0) for i in range(7))
        active, boundary = summary['legacy_round'](rows, True)
        self.assertEqual(summary['summarize'](active)[:3], (2_000_000, 0, 80))
        self.assertEqual(boundary, 2_000_000)
        with self.assertRaises(ValueError):
            summary['legacy_round'](rows[:-1], True)


if __name__ == '__main__':
    unittest.main()
