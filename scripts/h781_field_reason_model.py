'''Independent presentation-only prerequisite model; this does not execute C++ or DAW.'''
from itertools import product
import sys
from pathlib import Path
src=(Path(sys.argv[1])/'juce_shell/src/HyphaReadoutReasons.h').read_text()
for k in ['state.frameAvailable','state.channels > 0','state.cumulativeAvailable','state.bypassed','state.stalled','state.currentAvailable','return nullptr;']:
 assert k in src,k
def reason(frame,current,cumulative,bypass,stalled,channels,ch,accum):
 if not frame:return 'frame'
 if channels>0 and ch>=channels:return 'absent'
 if accum:return None if cumulative else 'session'
 if bypass:return 'bypass'
 if stalled:return 'hold'
 if not current:return 'current'
 return None
n=0
for frame,current,cumulative,bypass,stalled,channels,ch,accum in product([False,True],[False,True],[False,True],[False,True],[False,True],[0,1,2,8],range(8),[False,True]):
 if not frame and (current or cumulative):continue
 if current and (not cumulative or bypass or stalled):continue
 v=reason(frame,current,cumulative,bypass,stalled,channels,ch,accum)
 if not frame:assert v=='frame'
 elif channels>0 and ch>=channels:assert v=='absent'
 elif accum and cumulative:assert v is None
 elif not accum and current:assert v is None
 # A live non-finite field still has no identified cause; an accumulated reading
 # is not invalidated merely because current sound paused or bypassed.
 n+=1
print('coherent prerequisite model cases',n,'readout reason field only; 0 measurement value changes modeled')
