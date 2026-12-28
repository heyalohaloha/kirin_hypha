import fs from 'node:fs'; import path from 'node:path';
const F = f=>fs.readFileSync(path.join(process.argv[2]||'.',f),'utf8');
let n=0,fail=[]; const check=(name,ok)=>{++n;if(!ok)fail.push(name)};

const s=F('juce_shell/src/signal/ProductControllerObserve.h'),
g=F('juce_shell/src/signal/ProductStoppedPlanObservationV2.h'),
f=F('juce_shell/src/signal/ProductStoppedPilotFencedReviewV2.h');
const lookup=s.slice(s.indexOf('const auto observeCadence'),s.indexOf('reason = "BLOCKED BUFFER";'));
check('sample-after-binding',lookup.indexOf('localBlindPairBinding')<lookup.indexOf('stamp = hypha::live_compare::callbackWallNanos()')&&lookup.indexOf('stamp = hypha::live_compare::callbackWallNanos()')<lookup.indexOf('readMeasuredStoppedCadence'));
check('cubase-same-time',s.includes('cubaseWin, cadenceNow, cadence.first,cadence.second')&&s.includes('observeCadence(cadenceNow)'));
check('studio-sonar-same-time',s.includes('variant, cadenceNow, cadence.first,cadence.second')&&s.includes('sonarWin : controller_plan::StoppedPilotHost::studioWin'));
check('mac-after-hal',s.indexOf('readMacDeviceBufferCandidate (h)')<s.indexOf('observeStoppedMacPlanEntryV2 (localFamily, cadenceNow, cadence.first,cadence.second)'));
check('v1-never-fed-diagnostic',s.includes('configured-buffer ABI or mint a pair clock from one side.')&&s.indexOf('return false;',s.indexOf('configured-buffer ABI or mint a pair clock from one side.'))<s.indexOf('h.buffer = buffer.frames;'));
check('no-grant',g.includes('reviewMeasuredStoppedPilot (host, false, {}, now, nullptr, {})')&&g.includes('unprovenNative {}')&&f.includes('quiet->observer != expected.independentObserver')&&f.includes('fence->clearedBeforeFirstWrite'));
console.log(JSON.stringify({n,fail})); process.exitCode = fail.length ? 1 : 0;
