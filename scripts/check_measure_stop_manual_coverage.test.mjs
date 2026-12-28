import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import test from 'node:test';
const r=p=>readFileSync(new URL('../'+p,import.meta.url),'utf8');
const codeMap = {
    "start": "ADMISSION HOST PENDING PLUGIN_INITIALISING POST MODE OTHER_MEASUREMENT PREPARATION_LONG WIN_SIGNAL_FAMILY",
    "pair": "AMBIGUOUS_PAIR CONTROL IDENTITY NO_PRE_CHOSEN NO_PRE_FOUND PAIR PRE_NOT_RUNNING PRE_POST_BUILD_MISMATCH PRE_UNAVAILABLE STOPPED_PAIR",
    "transport": "AU_NO_CALLBACK AU_POSITION AU_RECORDING_OR_BYPASS AU_RENDER_CLOCK AU_TRANSPORT CLOCK DAW_PROCESSING_STOPPED MUTES_LEFT OFFLINE_RENDER OUTPUT PLAYING SIGNAL_OUTPUT WIN_SIGNAL_CLOCK",
    "device": "AU_CLOCK_PENDING AU_FORMAT AU_HOST_IDENTITY AU_INITIALISING AU_SEPARATE_PROCESS BUFFER BUFFER_SOURCE NATIVE_FORMAT_CHANGED OS VST_CALLBACK_SIZE_CHANGING WIN_SIGNAL_BUFFER",
    "plan": "PLAN_FORMAT_CHANGED PLAN_INCOMPLETE_SINE_CYCLE PLAN_LEVEL_DURATION_GRID PLAN_LISTEN_ONLY PLAN",
    "logic": "AU_LOGIC_BUFFER AU_LOGIC_PLAYING AU_LOGIC_STOPPED_CALLBACK LOGIC_DUPLICATE_POST LOGIC_DUPLICATE_PRE LOGIC_PRE_CHECK_NOT_QUIET LOGIC_PRE LOGIC_ROUTE",
    "reaper": "REAPER_AU_DEVICE_SOURCE REAPER_DEVICE_BUFFER REAPER_FAMILY REAPER_NO_RECENT_PROCESSING",
    "cubase": "CUBASE_DEVICE_BUFFER CUBASE_GEOMETRY_ONLY CUBASE_MAC_OUTPUT_ONLY CUBASE_NATIVE_CLOCK_UNVERIFIED CUBASE_NO_RECENT_PROCESSING CUBASE_OBSERVATION_CHANGED CUBASE_READING_PAIR CUBASE_STOPPED_TIMING",
    "studio": "STUDIO_NO_RECENT_PROCESSING STUDIO_PRO_DEVICE_BUFFER_HAL_ONLY STUDIO_PRO_DEVICE_BUFFER",
    "sonar": "SONAR_DEVICE_BUFFER SONAR_NO_RECENT_PROCESSING",
    "pro-tools": "AAX_MAC_OUTPUT_BUFFER AAX_NO_RECENT_PROCESSING AAX_PLAYBACK_ENGINE AAX_RECORDING_OR_BYPASS AAX_TRANSPORT_UNCONFIRMED"
};
const source=r('juce_shell/src/measure/MeasureLayout.h');
const en=r('docs/manual/measure_stopped.md');
const ja=r('docs/manual/measure_stopped.ja.md');
test('every fixed stopped notice is assigned to one existing section in both languages',()=>{
    const found = [...new Set([...source.matchAll(/"BLOCKED ([A-Z0-9 ]+)"/g)].map(m=>m[1]))].sort();
    const mapped=Object.values(codeMap).flatMap(cs=>cs.split(' ').map(s=>s.replaceAll('_',' '))).sort();
    assert.deepEqual(found,mapped);
    for (const id of Object.keys(codeMap))
        for (const doc of [en,ja]) assert.ok(doc.includes('<a id="'+id+'"></a>'),id);
});
test('specific support wording points to existing settings and does not imply qualification',()=>{
    const catalog=r('juce_shell/src/HyphaJapaneseMeasureStops.cpp');
    const pair=r('docs/manual/screen_and_keys.md');
    for (const key of ['Run FX when stopped','Device Block Size','Dropout Protection','Always Stream Audio Through FX','H/W Buffer Size']) {
        assert.ok(catalog.includes(key),key);
        assert.ok(ja.includes(key)&&en.includes(key),key);
    }
    assert.ok(ja.includes('ASIO-Guard')&&en.includes('ASIO-Guard'));
    assert.ok(en.includes('[Recorded checks by host and format](screen_and_keys.md#stopped-measurement-by-host)'));
    assert.ok(ja.includes('[DAW・形式ごとの既存認定と開始条件](screen_and_keys.md#stopped-measurement-by-host)'));
    assert.match(pair,/A setup guide does not guarantee that a stopped measurement can start/);
    assert.match(pair,/Logic Pro \/ macOS AU[^\n]*Start offered[^\n]*In the support table/);
    assert.match(pair,/Cubase \/ macOS VST3[^\n]*Start unavailable[^\n]*cannot start/);
    assert.match(en,/allows a stopped start in Logic Pro \(AU, macOS 14\.2 or later\), Studio Pro \(AU and VST3\), REAPER \(VST3\), Live \(VST3\), Bitwig Studio \(VST3\) and Pro Tools \(AAX, macOS 14\.2 or later\) on Mac, and Cubase, Studio Pro, REAPER and Sonar \(VST3\) and Pro Tools \(AAX\) on Windows\./);
    assert.doesNotMatch(en+ja,/all DAWs (?:can|are supported)|SOUND cannot start|SOUNDでは.{0,30}(?:AUTO|SIGNAL)/i);
});
test('both existing manual entries link to the new guide',()=>{
    assert.match(r('docs/manual/screen_and_keys.md'),/measure_stopped\.md/);
    assert.match(r('docs/manual/watched_level_after_stop.ja.md'),/measure_stopped\.ja\.md/);
});

test('both guides distinguish stopped setup from the per-feature candidate results', () => {
    const notes=r('docs/release/1.1.60-notes-draft.md');
    for (const guide of ['measure_stopped.md','measure_stopped.ja.md'])
        assert.ok(notes.includes('../manual/'+guide), guide);
    for (const guide of ['screen_and_keys.md','watched_level_after_stop.ja.md'])
        assert.ok(r('docs/manual/'+guide).includes('../release/1.1.60-daw-feature-evidence.md'),guide);
});

test('Windows Cubase and Sonar notes do not promote playback or diagnostics to a stopped run', () => {
    const notes = r('docs/release/1.1.60-notes-draft.md').split('Internal review only')[0];
    const [jp, english] = notes.split('## English');
    assert.match(jp, /WindowsはCubase・Studio Pro・REAPER・Sonar（VST3）とPro Tools（AAX）です。/);
    assert.match(jp, /MacはLogic Pro[^\n]*・Pro Tools（AAX、macOS 14\.2以降）です。Windows/);
    assert.doesNotMatch(jp, /は確認中です/);
    assert.match(english, /On Windows: Cubase, Studio Pro, REAPER and Sonar \(VST3\) and Pro Tools \(AAX\)\./);
    assert.match(english, /Live \(VST3\), Bitwig Studio \(VST3\) and Pro Tools \(AAX, macOS 14\.2 or later\)\. On Windows/);
    assert.doesNotMatch(english, /is still being checked/);
    const current = r('docs/release/1.1.60-daw-feature-evidence.md');
    for (const host of ['Cubase','Sonar']) {
        const row = current.split('\n').find(line => line.startsWith('| '+(host==='Sonar'?'Cakewalk Sonar':host)+' | Windows, VST3 |'));
        assert.match(row, /Yes \/ 始められる/);
        assert.doesNotMatch(row, /\bAvailable\b/);
    }
    assert.match(en, /allows a stopped start in Logic Pro \(AU.*Sonar \(VST3\) and Pro Tools \(AAX\) on Windows\./);
    assert.match(en, /Live \(VST3\), Bitwig Studio \(VST3\) and Pro Tools \(AAX, macOS 14\.2 or later\) on Mac/);
    assert.doesNotMatch(en, /is still being checked/);
    assert.match(ja, /WindowsはCubase・Studio Pro・REAPER・Sonar（VST3）とPro Tools（AAX）です。/);
    assert.match(ja, /MacはLogic Pro[^\n]*・Pro Tools（AAX、macOS 14\.2以降）です。Windows/);
    assert.doesNotMatch(ja, /MacのPro Tools（AAX[^）]*）は確認中/);
});
