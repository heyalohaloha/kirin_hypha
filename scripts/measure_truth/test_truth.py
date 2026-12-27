import unittest
import math
import numpy as np
from truth import *
from make_fixture import recipe
class TruthTest(unittest.TestCase):
    def test_reference_sine(self):
        for rate in RATES:
            x=recipe('tone_-23',rate);v=measure(x,rate,False)
            self.assertAlmostEqual(v['sample_peak_db'],-23,places=2)
            self.assertAlmostEqual(v['rms_db'],-23-10*math.log10(2),places=4)
            self.assertLess(abs(v['lufs_i']+23),.1)
            self.assertLess(abs(v['lufs_s']+23),.1)
            self.assertLess(abs(v['lra']),.01)
    def test_stereo(self):
        for case,want,side in [('center',1,0),('anti',-1,1),('left',None,.5)]:
            v=measure(recipe(case,48000),48000,False)
            self.assertEqual(v['correlation_3s'],want)
            self.assertAlmostEqual(v['side_fraction'],side,places=12)
    def test_vu(self):
        v=vu_step()
        self.assertAlmostEqual(v['response_300ms'],.99,places=12)
        self.assertEqual(v['vu_overshoot_pct'],1.25)
    def test_tp(self):
        for phase in ('0','45','67.5'):
            x=recipe('tp'+phase,48000).astype(float)
            a=true_peak(x,16);b=true_peak(x,32)
            self.assertLess(abs(a-b),.03)
            self.assertLess(abs(a+1),.2)
    def test_silence(self):
        v=measure(recipe('silence',48000),48000,False)
        for k in ('lufs_m','lufs_s','lufs_i','lra','rms_db','crest_db','correlation'):
            self.assertIsNone(v[k])
if __name__=='__main__':unittest.main()
