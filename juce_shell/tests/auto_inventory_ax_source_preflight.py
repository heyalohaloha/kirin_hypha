"""Independent source-coupled model of the normal AUTO AX reading boundary."""
from pathlib import Path
import sys
r=Path(sys.argv[1])/"juce_shell/src"
ax=(r/"measure/ResultInventorySurface.h").read_text()
surface=(r/"measure/AutoInventoryPainter.cpp").read_text()
model=(r/"signal/ProductSignalTypes.h").read_text()
producer=(r/"signal/ProductAutoRows.h").read_text()
assert 'p.qualifier == 1 ? "UNSETTLED" : "NO QUIET REFERENCE"' in producer
assert "' dBFS RMS'" not in producer
assert '+ " dBFS RMS" : juce::String()' in producer
assert 'if (origin.valid() || ! reading.endsWith (" dB")) return false;' in model
assert 'if (title == "DISTORTION") return state.startsWith ("THD ") && (reading.contains (" ... ") || reading.startsWith ("<= "));' in model
assert '(state == "STABLE" || state == "HISTORY" || state == "VARYING")' in model
new='bool presentsReading (bool haveSelectablePoint) const' in model
if new:
    assert 'return reading.isNotEmpty() && (haveSelectablePoint || displayOnlySummary());' in model
    assert 'const bool show = entry.presentsReading (measured != nullptr);' in surface
    assert ax.count('! surface.presentsReading (*row)')==2
    assert 'automatic.lookup (row.origin) != nullptr' in ax
else:
    assert 'const bool show = (measured != nullptr || entry.displayOnlySummary()) && entry.reading.isNotEmpty();' in surface
    assert 'return row->reading.isEmpty()' in ax and 'return (row->reading.isEmpty() ? none' in ax
assert 'row->reading.isEmpty()\n                || ! owner.measurement.automatic.lookup (row->origin)) return false;' in ax

def summary(title,state,reading,origin):
    if origin or not reading.endswith(" dB"): return False
    if title=="DISTORTION": return state.startswith("THD ") and (" ... " in reading or reading.startswith("<= "))
    return title in ("AMPLITUDE","DYNAMICS") and state in ("STABLE","HISTORY","VARYING")

tests=[
    ("specific current reading","LOUDNESS","",-1,"-18.0 LUFS",True,True),
    ("measured zero","AMPLITUDE","",-1,"0.00 dB",True,True),
    ("observed point but empty","AMPLITUDE","",-1,"",True,False),
    ("stale origin","LOUDNESS","",-1,"-18.0 LUFS",False,False),
    ("missing repeatedly appearing point","AMPLITUDE","",-1,"0.00 dB",False,False),
    ("unsettled bounded RMS has reason only","DYNAMICS","UNSETTLED",0,"-40.00 ... -35.00 dBFS RMS",False,False),
    ("no quiet reference","DYNAMICS","NO QUIET REFERENCE",0,"",False,False),
    ("history read only, 0 measured","DYNAMICS","HISTORY",0,"0.00 dB",False,True),
    ("history without presented unit","DYNAMICS","HISTORY",0,"0.00 dBFS RMS",False,False),
    ("coherent source THD summary","DISTORTION","THD -24 dBFS",0,"-4.00 ... -2.00 dB",False,True),
    ("THD bound of the same run","DISTORTION","THD -18 dBFS",0,"<= -132.4 dB",False,True),
    ("bound without its THD tone","DISTORTION","BELOW FLOOR",0,"<= -132.4 dB",False,False),
    ("pending SWEEP status not measurement value","DISTORTION","CHECKING",0,"SWEEP 3/6",False,False),
    ("not a summary family","LOUDNESS","HISTORY",0,"1.00 dB",False,False),
    ("past reason not current measurement","DYNAMICS","UNSETTLED",0,"1.00 dB",False,False),
]
failed=0
for name,t,s,id,reading,point,want in tests:
    painted=bool(reading) and (point or summary(t,s,reading,id!=0))
    readout=painted if new else bool(reading)
    good=readout==want and painted==want
    failed+=not good
    print(("PASS" if good else "FAIL"),name,"paint",painted,"AX",readout,"expected",want)
print(f"{len(tests)-failed}/{len(tests)} pure evidence cases; not the actual screen reader")
sys.exit(bool(failed))
