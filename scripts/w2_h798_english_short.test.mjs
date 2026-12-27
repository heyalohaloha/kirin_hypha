import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
const read=p=>readFileSync(new URL('../'+p,import.meta.url),'utf8');
const layout=()=>read('juce_shell/src/measure/MeasureLayout.h');
test('six changes retain exact bilingual keys and clear next steps',()=>{
 const cases=[
 ['BLOCKED VST CALLBACK SIZE CHANGING','Audio blocks are changing.\\nDevice buffer is separate.\\nKeep setup; Hypha will recheck.','HyphaJapaneseObservatory.cpp'],
 ['BLOCKED HOST','Stopped audio is unconfirmed.\\nChoose the measurement track,\\nthen its PRE in POST.','HyphaJapaneseMeasureStops.cpp'],
 ['BLOCKED OS','Needs macOS 14.2 or later.\\nCheck About This Mac before Start.','HyphaJapaneseMeasureStops.cpp'],
 ['BLOCKED CUBASE GEOMETRY ONLY','Stopped blocks received.\\nCheck Studio Setup driver buffer.\\nBlock size is not the device buffer.','HyphaJapaneseMeasureStops.cpp']
 ];
 for(const [code,text,ja] of cases) {
  assert.ok(layout().includes('if (code == "'+code+'") return "'+text+'";'),code);
  assert.ok(read('juce_shell/src/'+ja).includes('{ "'+text+'", u8"'),ja);
 }
 const app=read('juce_shell/src/HyphaReferenceAppEntry.h'),ja=read('juce_shell/src/HyphaJapaneseReference.cpp');
 assert.match(app,/returningToDaw\(\) \? "Windows audio output disconnected\."\s*:\s*"Windows audio output disconnected\.\\nCheck the app playback device\."/);
 for(const text of ['Windows audio output disconnected.','Windows audio output disconnected.\\nCheck the app playback device.'])assert.ok(ja.includes('{ "'+text+'", u8"'));
});
test('device buffer and processing block are still different; action and guide labels match',()=>{
 const buf=read('juce_shell/src/measure/DeviceBufferPrompt.h'),manual=read('docs/manual/measure_stopped.md');
 assert.match(buf,/chooseDeviceBufferLabel = "Choose device buffer"/);
 assert.match(manual,/MENU → Device buffer for AUTO and SIGNAL/);
 assert.match(layout(),/Device buffer is separate/);
 assert.match(layout(),/Block size is not the device buffer/);
 assert.match(read('docs/manual/reference.md'),/Windows audio output disconnected\./);
 assert.match(read('docs/manual/reference.ja.md'),/Windowsで音の出力が切れました。/);
});
