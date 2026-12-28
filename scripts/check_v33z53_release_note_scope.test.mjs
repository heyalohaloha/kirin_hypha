import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import test from 'node:test';
const r=p=>readFileSync(new URL('../'+p,import.meta.url),'utf8');
const pub=r('docs/release/1.1.60-notes-draft.md').split('<!--\nInternal review only')[0];
const log=r('CHANGELOG.md');
test('earlier EBU engine and 22 comparisons are not current-build DAW verification',()=>{
    assert.match(pub,/EBU v05.*過去のファイル試験.*測定エンジン.*68本.*22項目.*最大M\/S/);
    assert.match(pub,/EBU v05.*earlier file audit.*68 mono and stereo files.*22 reported I\/LRA\/TP.*maximum M\/S/);
    assert.match(log,/Neither verifies the current candidate in a DAW/);
});
test('public summary has a dynamic host list and no assumed shipping support',()=>{
    const link=/\(\.\.\/manual\/screen_and_keys\.md#auto-and-signal\)/g;
    assert.equal([...pub.matchAll(link)].length,2);
    assert.match(r('docs/manual/screen_and_keys.md'),/^### AUTO and SIGNAL$/m);
    assert.match(log,/^### 日本語$/m);
    assert.doesNotMatch(pub,/U07Q|v33z[0-9]+|every DAW has passed|全DAWで動作|SOUND cannot start/i);
    assert.match(pub,/AAX package, where offered/);
    assert.match(pub,/Mono and stereo; SOUND measures two-channel stereo/);
});

test('bilingual release feature copy does not promote a blocked start into a result', () => {
    assert.match(pub,/案内が出ただけでは測定は始まりません/);
    assert.match(pub,/A notice does not start a measurement/);
    assert.match(pub,/A live Watch display is not a reopened measurement result/);
    assert.match(pub,/Previously saved record files are not deleted/);
    assert.doesNotMatch(pub,/(?:all DAWs|every DAW) (?:can start|can run)|全DAWで測定可能|5\.1 (?:is available|is supported)/i);
});
