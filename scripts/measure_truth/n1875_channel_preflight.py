import pathlib,csv,io,sys
p=pathlib.Path(sys.argv[1])
read=lambda path:(p/path).read_text()
files=[("CSV helper","crates/kirin_measure/src/measure_auto_file_channels.rs"),("UI","juce_shell/src/measure/MeasuredChannel.h")]
for name,path in files:
 assert (p/path).is_file(),name
csvsrc=read(files[0][1]);uisrc=read(files[1][1])
assert 'append_records(csv' in csvsrc and 'if quoted && b.get' in csvsrc
assert 'captured_channels' in read('crates/kirin_measure/src/measure_auto_session.rs')
assert '#[serde(skip)] // Internal measured route' in read('crates/kirin_measure/src/measure_auto_session.rs')
assert 'let csv = channels::append_channels(&csv,s,curves)' in read('crates/kirin_measure/src/measure_auto_file.rs')
assert 'selected.measuredChannels = host.channels' in read('juce_shell/src/signal/ProductAutoRows.h')
assert 'scope = show' in read('juce_shell/src/measure/AutoInventoryPainter.cpp')
assert all(k in uisrc for k in ('"MONO"','"L/R max"','"L+R"','"MID"','"SIDE"'))
assert 'headingLabel' in read('juce_shell/src/measure/AutoInventoryCard.inc')
# A separate old-reader model for all prior 25 columns, including reason quotes.
rows=[['identity','ordinal','plan','frequency_hz','level_cdbfs','take','receipt','gain_db','state','metric','unit','value','spread','basis','curve','x','pre','post','delta','low','high','x_unit','delta_unit','row_hz','reason']]
for n in range(1,35):
 row=['']*25;row[0]='test';row[1]=str(n);row[8]='measured';row[9]='gain';row[11]='-1.25';row[24]='reason, "quote"\r\nnext' if n%2 else '';rows.append(row)
def dump(rows):
 f=io.StringIO(newline='');csv.writer(f,lineterminator='\r\n').writerows(rows);return f.getvalue()
prior=list(csv.reader(io.StringIO(dump(rows))))
new=list(csv.reader(io.StringIO(dump([r+['channel' if i==0 else ('L' if i%2 else 'MONO')] for i,r in enumerate(rows)]))))
assert all(a==b[:25] for a,b in zip(prior,new))
old_dict=list(csv.DictReader(io.StringIO(dump(rows))))
new_dict=list(csv.DictReader(io.StringIO(dump(new))))
assert all(a=={k:b[k] for k in a} for a,b in zip(old_dict,new_dict))
print('source contract and independent prior-column readers: 34 name and 34 positional rows; product native not run')

assert "report.kind == 48 && (1..=3).contains(&silent)" in read("crates/kirin_hypha_ffi/src/measure_product_handoff.rs")
assert "*silent=SilentChannelProof::from_capture" in read("crates/kirin_hypha_ffi/src/measure_recipe_worker.rs")
assert "self.silent_mask &= silent.mask()" in read("crates/kirin_hypha_ffi/src/measure_product_body.rs")
assert "unreadChannelReason(p.levels[2][4],p.levels[2][3])" in read("juce_shell/src/signal/ProductAutoRows.h")
assert "startsWith(\"No signal\")" in read("juce_shell/src/measure/ResultInventorySurface.h")
print("silent proof source boundaries present; native execution pending")
