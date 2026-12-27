import pathlib,sys
base=pathlib.Path(sys.argv[1]); ui=base/'juce_shell/src'
layout=(ui/'measure/MeasureLayout.h').read_text()
prompt=(ui/'measure/DeviceBufferPrompt.h').read_text()
jp=(ui/'HyphaJapaneseMeasureStops.cpp').read_text()
strings=[
r'Device buffer unverified.\nCheck Audio Setup > Audio Device.',
'Check Audio Setup > Audio Device',
'Device buffer unverified. In Audio Setup > Audio Device, check Device Buffer Size (Studio One: Device Block Size), not Dropout Protection. Choose the same device buffer in Hypha if offered. Keep playback stopped. The setting alone does not verify shared PRE/POST timing. To measure playback instead, choose SOUND.',
r"Check Device Buffer Size in Studio Pro's Audio Setup.\nPick the same value with Choose device buffer."]
checks=[]
for s in strings:
 checks += [(s[:45]+' source', '"'+s+'"' in layout+prompt),(s[:45]+' JA','{ "'+s+'", u8"' in jp)]
checks += [('Mac HAL distinct', 'Mac output buffer verified. Studio Pro processing size while stopped is unverified.' in layout),
('generic SIGNAL timing unchanged',r'Stopped timing unverified.\nPlayback: measure in SOUND.' in layout),
('generic SIGNAL buffer unchanged',r'Device buffer unverified.\nPlayback: measure in SOUND.' in layout)]
for name,ok in checks: print('PASS' if ok else 'FAIL',name)
sys.exit(not all(ok for _,ok in checks))
