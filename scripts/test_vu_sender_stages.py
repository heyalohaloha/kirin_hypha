import unittest
from analyze_vu_sender_stages import summary
class Timing(unittest.TestCase):
    def test_scope_and_clock(self):
        rows=['vu_stages_v1\tu\t1\t2\t1000000\t900000\t1200000\t1400000\t1500000\t1600000',
              'vu_stages_v1\tu\t1\t4\t43666667\t44000000\t44200000\t44400000\t44500000\t44600000']
        s=summary(rows)[0]
        self.assertEqual(s['distinct_commits'],2)
        self.assertAlmostEqual(s['observed_commit_span_hz'], 1e9 / (44600000 - 1600000))
        self.assertEqual(s['max_and_median_ms']['callback_to_commit'][0], .933333)
        self.assertIsNone(summary(rows[:1])[0]['observed_commit_span_hz'])
        self.assertEqual(s['observed_commit_span_ms'],43.0)
        self.assertIs(s['rate_window_edges_observed'],False)
        self.assertIsNone(summary(rows[:1])[0]['observed_commit_span_ms'])
        self.assertIn('not a 30 Hz / 100 ms acceptance result', s['clock_scope'])
        self.assertAlmostEqual(s['max_and_median_ms']['source_interval'][1],42.666667)
        self.assertEqual(s['max_and_median_ms']['atomic'][1],.1)
        self.assertEqual(len(summary([rows[0],rows[1].replace('\tu\t','\tv\t')])),2)
        with self.assertRaises(ValueError): summary(rows+rows)
        with self.assertRaises(ValueError): summary([rows[0].replace('1600000','1300000')])
        self.assertEqual(summary(['vu_skip_v1\tu\t1\t2\tfail','publish_v1\tu\t1\t2\tsent']),[])

    def test_span_can_hide_one_late_commit_interval(self):
        def row(scope, seq, source):
            return '\t'.join(map(str,['vu_stages_v1',scope,'fmt',seq,source,source,source,source,source,source]))
        rows = [row('pre', 10+i, t) for i, t in enumerate((1, 10_000_001, 20_000_001, 62_000_001, 72_000_001))]
        result = summary(rows)[0]
        self.assertGreater(result['observed_commit_span_hz'], 30)
        self.assertEqual(result['intervals_over_30_hz_budget'], 1)
        self.assertEqual(result['unobserved_sequence_values_between_commits'], 0)
        gap = summary([row('pre',2,1),row('pre',4,11_000_001)])[0]
        self.assertEqual(gap['unobserved_sequence_values_between_commits'], 1)
        self.assertEqual(gap['intervals_over_30_hz_budget'], 0)
        self.assertEqual(summary([row('pre',1,1)])[0]['intervals_over_30_hz_budget'], 0)
        with self.assertRaisesRegex(ValueError, 'nonmonotonic sequence'):
            summary([row('pre',4,1),row('pre',3,11_000_001)])
        self.assertEqual(len(summary([row('pre',4,1),row('post',1,11_000_001)])), 2)

if __name__=='__main__': unittest.main()
