"""Exact product declaration and body extraction for a scalar-only probe.
Not a linked product/native test. Verify no copied formula or hidden edits."""
from pathlib import Path
import hashlib
base=Path('juce_shell/src/reference_audition')
h=(base/'ReferenceRuntimeV2Blind.h').read_text()
c=(base/'ReferenceRuntimeV2BlindState.cpp').read_text()
declaration=h[h.index('    struct RuntimeV2BlindGainPlan'):h.index('    RuntimeV2BlindGainPlan planRuntimeV2BlindGain')]
body=c[c.index('    RuntimeV2BlindGainPlan planRuntimeV2BlindGain'):c.index('    void RuntimeV2Blind::resetSession')]
out='#include <cmath>\n#include <algorithm>\nnamespace hypha::reference_audition {\n'+declaration+body+'}\n'
Path('/tmp/hn1751-blind-plan.h').write_text(out)
print(hashlib.sha256(out.encode()).hexdigest())
