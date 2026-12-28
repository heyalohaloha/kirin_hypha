import fs from 'node:fs'; import path from 'node:path';
const F = f=>fs.readFileSync(path.join(process.argv[2]||'.',f),'utf8');
let n=0,fail=[]; const check=(name,ok)=>{++n;if(!ok)fail.push(name)};

const r=F('README.md'),n0=F('docs/release/1.1.60-notes-draft.md'),s=F('docs/release/1.1.60-site-copy.md'),
 m=F('docs/release/1.1.60-daw-feature-evidence.md');
const o=F('juce_shell/src/signal/PassiveObservation.h'),c=F('juce_shell/src/signal/ProductController.cpp'),
f=F('crates/kirin_hypha_ffi/src/measure_signal_product.rs'),q=F('crates/kirin_measure/src/measure_probe_qualification.rs');
const useLiveSound = /Use SOUND for (?:live playback|measurement during playback)/;
const oldSignalIsNotNew = /(?:A retained SIGNAL result can be viewed during playback; that does not start another measurement|Viewing a saved or retained SIGNAL result during playback does not start a new measurement)/;
const stoppedEnglish = /For a new AUTO or SIGNAL run, (?:stop the DAW and press Start when offered for the current route|stop playback and recording\. If the current route offers the start confirmation, check that the DAW master is silent and press the displayed button once)/;
const stoppedJapanese = /AUTO・SIGNALで新(?:しく|たに)測るときは(?:、DAWを停止し、現在の経路で開始が表示された場合に押します|再生と録音を止め、今の経路で開始の確認が出た場合にだけ、DAWのマスターが無音であることを確かめて表示されたボタンを一度押します)/;
check('public-distinguishes-playing',[r,n0,m].every(a=>useLiveSound.test(a)&&oldSignalIsNotNew.test(a)&&a.includes('新しい測定は始まりません'))&&s.includes('Elsewhere, use SOUND while playing')&&s.includes('その他の組では、再生しながらSOUNDで測ります'));
check('explicit-stop-and-press',[r,n0,m].every(a=>stoppedEnglish.test(a)&&stoppedJapanese.test(a))&&s.includes('normally you press twice'));
check('release-scope-not-overstated',[r,m].every(a=>!a.includes('Checking / 確認中')&&!a.includes('「確認中」の行')&&a.includes('Not checked on Mac: saving an Ableton Live set'))&&[n0,s].every(a=>!a.includes('is still being checked')&&!a.includes('は確認中です')&&a.includes('Pro Tools (AAX, macOS 14.2 or later)')&&a.includes('Pro Tools（AAX、macOS 14.2以降）'))&&!(r+n0+s+m).includes('Stopped start is unverified in this candidate'));
check('no-auto-start-promise',!r.includes('automatic start requires')&&!r.includes('pairs that can start are listed'));
check('matrix-keeps-feature-keys',(m.match(/^\| Studio Pro \| Mac, (?:AU|VST3) \| Yes/gm)||[]).length===2 && /^\| Pro Tools \| Mac \(macOS 14\.2\+\), AAX \| Yes \/ 始められる \|/m.test(m));
check('playing-blocked-source',o.includes('f.transport == 1 && f.recording == 1')&&o.includes('f.transport == 2 ? ReadState::playing'));
check('old-SIGNAL-not-new',c.includes('displayCompletedSignalWhilePlayback (')&&c.includes('the next press, not the accepted result')&&c.includes('pathWasInterrupted'));
check('actual-pair-list',f.includes('match approved_probe_pair_for_mode(automatic, route, pre_host, a, post_host, z)')&&q.includes('family: HostFamily::LogicPro,')&&q.includes('wrapper: Wrapper::Au,'));
console.log(JSON.stringify({n,fail})); process.exitCode = fail.length ? 1 : 0;
