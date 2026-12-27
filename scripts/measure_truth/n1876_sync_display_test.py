import pathlib,sys
r=pathlib.Path(sys.argv[1])/'juce_shell/src'
controller=(r/'signal/ProductController.cpp').read_text()
auto=(r/'signal/ProductAutoRows.h').read_text()
terminal=(r/'measure/SignalTerminalStatus.h').read_text()
painter=(r/'measure/SignalPlanPainter.cpp').read_text()
jp=(r/'HyphaJapaneseAnalysis.cpp').read_text()
checks={
'qualifier4/5 branch': 'point.kind == 4 && point.qualifier >= 4' in controller,
'unread separate': '"DELAY UNREAD RETRY"' in controller,
'unstable separate': '"DELAY UNSTABLE RETRY"' in controller,
'qualifier3 label': '"DELAY BY FREQUENCY  "' in controller,
'qualifier2 label': '"NO SINGLE DELAY  "' in controller,
'no numbers + hold': 'if (! autoListHold.holds (result)) result.points.clear();' in controller,
'AUTO no numbers': 'entry.reading.clear();entry.origin={}; entry.state=p.qualifier==5?"DELAY UNSTABLE":"Delay unmeasured"' in auto,
'AUTO two arrivals': 'p.qualifier == 2 ? "Two arrivals"' in auto,
'compact wire': 'compactDelayTerminal (terminalReason)' in painter,
'full EN': 'Delay is not a single value. Check the processing in between and measure again while stopped.' in terminal,
'full JA': '遅延を1つに決められません。間の処理を確認し、止めたまま測り直してください' in jp,
'compact EN/JA keys': all(('"'+k+'"' in terminal and '"'+k+'"' in jp) for k in ('Delay unstable. Check processing; retry stopped.','Delay unmeasured. Check processing; retry stopped.')),
'500 lines': len(controller.splitlines())<=500}
for k,v in checks.items():print('PASS' if v else 'FAIL',k)
sys.exit(not all(checks.values()))
