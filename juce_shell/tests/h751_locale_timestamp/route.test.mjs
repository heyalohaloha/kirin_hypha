import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {fileURLToPath} from 'node:url';
import {join} from 'node:path';
const root=process.env.H751_SOURCE_ROOT ?? fileURLToPath(new URL('../../..',import.meta.url));
const read=f=>readFileSync(join(root,'juce_shell/src',f),'utf8');
// 診断の記録の行は、書き手ごとに 1 つ。どれも書く瞬間の差を持つ時刻の部品で始まる。
// 書き手を足したら、行の名をここへ足す。
const rowWriters=[
 ['REPEATED',/<< "\\t" << tag\s*<< "\\tREPEATED/],
 ['admission reason',/<< "\\t" << why\s*<< "\\tpre="/],
 ['LOGIC_REQUEST',/<< "\\t"\s*<< \(accepted \? "LOGIC_REQUEST_ACCEPTED"/],
 ['SIGNAL_WITNESS',/<< "\\tSIGNAL_WITNESS/],
 ['peer note',/\+ "\\t" \+ peerRow \(note\)/],
 ['OWN_PLUGIN_CLOCKS',/<< "\\tOWN_PLUGIN_CLOCKS/],
 ['SIGNAL_WAIT',/<< "\\tSIGNAL_WAIT/],
 ['LOGIC_AUTO_PRESS',/<< "\\tLOGIC_AUTO_PRESS"/],
 ['AU_HOST_PROPERTY',/<< "\\tAU_HOST_PROPERTY/],
 ['STOPPED_CLOCK',/<< "\\tSTOPPED_CLOCK"/],
];
test('every diagnostic row writer and the unrenamed prepared_utc writer use one instant-aware timestamp',()=>{
 const diag=read('signal/ProductAdmissionDiag.cpp');
 const u07q=read('u07q/Controller.cpp');
 const route=/hypha::evidence_timestamp::localIso8601\s*\(juce::Time::getCurrentTime\(\)\)/;
 // 時刻の部品から次の時刻の部品の手前までが、1 つの行の書き出し。
 const stamped=diag.split(new RegExp(route.source)).slice(1);
 for(const [name,row] of rowWriters){
  const at=stamped.filter(piece=>row.test(piece.split(';')[0]));
  assert.equal(at.length,1,`${name} row starts with the shared timestamp exactly once`);
 }
 assert.equal(stamped.length,rowWriters.length,'a new timestamped row is listed here');
 assert.equal((diag.match(/getCurrentTime/g)??[]).length,rowWriters.length,'no other clock text in the diagnostic file');
 assert.equal((u07q.match(new RegExp(route.source,'g'))??[]).length,1);
 assert.match(u07q,/setProperty\s*\("prepared_utc",\s*hypha::evidence_timestamp::localIso8601/);
 assert.doesNotMatch(diag+u07q,/toISO8601/);
});
