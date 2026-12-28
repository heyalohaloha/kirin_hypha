// stoppedall: stopped AUTO/SIGNAL beyond Logic AU. Source contract only (no build).
// Run: node juce_shell/tests/n1157StoppedAllConfirmedBuffer.mjs [repo]
import fs from 'node:fs'; import path from 'node:path';
const F = f => fs.readFileSync(path.join(process.argv[2] || '.', f), 'utf8').replace(/\r\n/g, '\n');
let n = 0; const fail = []; const check = (name, ok) => { ++n; if (!ok) fail.push(name); };

const hb = F('juce_shell/src/signal/HostBuffer.h'), hbc = F('juce_shell/src/signal/HostBuffer.cpp');
const obs = F('juce_shell/src/signal/ProductControllerObserve.h');
const book = F('juce_shell/src/signal/ConfirmedDeviceBuffer.h');
const entry = F('juce_shell/src/signal/ProductConfirmedBufferEntryV1.h');
const ctl = F('juce_shell/src/signal/ProductConfirmedBufferController.h');
const menu = F('juce_shell/src/PluginEditorOperations.cpp');
// The size list is built in one header; MENU and AUTO / SIGNAL's button open the same one.
const sizes = F('juce_shell/src/PluginEditorDeviceBufferSizes.h');
const state = F('juce_shell/src/PluginProcessorState.cpp');
const ja = F('juce_shell/src/HyphaJapaneseObservatory.cpp');
const q = F('crates/kirin_measure/src/measure_probe_qualification.rs');
const rt = ['juce_shell/src/ProcessorAudioCallback.h', 'juce_shell/src/HyphaSignalNativeCallback.h',
  'juce_shell/src/signal/ProductPair.h', 'juce_shell/src/signal/PassiveObservation.h'].map(F);

const fresh = hb.slice(hb.indexOf('constexpr bool freshConfiguredBuffer'), hb.indexOf('// Read off the audio thread'));
check('fresh-accepts-real-sources-and-user-choice', /BufferSource::logicDevice \|\| e\.source == BufferSource::reaper/.test(fresh)
  && fresh.includes('BufferSource::playbackEngine') && fresh.includes('BufferSource::userConfirmed'));
check('fresh-never-accepts-unknown-or-geometry', !fresh.includes('BufferSource::unknown') && !fresh.includes('cubaseDriver'));
check('readback-never-substitutes-a-choice', !hbc.includes('userConfirmed')
  && hbc.includes('coreAudioDevice (h, BufferSource::logicDevice, separateLogicAu)')
  && hbc.includes('evidence.source = BufferSource::reaper'));
check('choice-only-when-no-host-readback', /auto buffer = readHostBuffer \(h, nativeHostContext\.reaper, separateAu\);\n\s+if \(! buffer\.valid && confirmedFrames\)/.test(obs)
  && obs.includes('const auto confirmedFrames = separateAu ? 0u : confirmedDeviceBuffer (h, e, confirmedIdentity);'));
check('cubase-windows-geometry-lane-kept-until-confirmed', obs.includes('if (isCubaseStoppedRenderHost (h) && ! confirmedFrames)'));
check('rebound-and-format-checks-still-after-choice', obs.indexOf('BufferSource::userConfirmed') < obs.indexOf('BLOCKED NATIVE FORMAT CHANGED')
  && obs.indexOf('BufferSource::userConfirmed') < obs.indexOf('freshConfiguredBuffer (buffer, h.prepare, afterBuffer, h.deviceIdentity)'));
const eligible = book.slice(book.indexOf('constexpr bool eligible'), book.indexOf('enum : unsigned'));
check('au-only-studio-pro-and-reaper-and-mac-protools-not-eligible', eligible.includes('if (wrapper != 2) return false;')
  && eligible.includes('if (wrapper == 1) return ! windows && (name == "Studio Pro" || name == "Studio One");')
  && eligible.includes('if (wrapper == 3) return windows && name == "ProTools";') && !/REAPER|reaper|Logic/.test(eligible));
check('listed-sizes-only', /choices \{\s*32, 64, 96, 128, 192, 256, 384, 441, 480, 512, 1024, 2048, 4096 \}/.test(book)
  && book.includes('if (r.post != 1 || ! accepts (r.offered, r.frames) || ! usable (r)) return false;')
  && ctl.includes('! confirmed_buffer::accepts (offer.offered, frames)) return false;'));
check('arriving-sizes-are-offered-and-fixed-at-open', ctl.includes('confirmed_buffer::arriving (h.frames)')
  && menu.includes('bufferOffer.offered, bufferOffer.remembered') && /\{ deviceBufferOfferedFirst, deviceBufferOfferedLast, MenuRoute::deviceBuffer \}/.test(menu));
check('reprepare-or-rate-ends-it', book.includes('withdraw(); // the host re-prepared this side')
  && book.includes('withdraw(); // a new rate or format is a new preparation'));
check('late-side-must-confirm-again', book.includes('r.now - confirmedAt > joinWindowNs') && book.includes('joinWindowNs = 10000000000ull'));
check('message-thread-book-never-blocks', entry.includes('std::try_to_lock') && ctl.includes('! messageThread()'));
check('eligibility-before-identity-read', ctl.indexOf('confirmed_buffer::eligible (h.wrapper') < ctl.indexOf('readSignalIdentity ('));
// The audio thread never reaches the book; it may only compare the published identity of the
// confirmation (audit v392t S4). `relied` is read once when a pair is built.
check('no-audio-thread-use', rt.map(s => s.replace('#include "ConfirmedDeviceBuffer.h"', '')).every(s => !/confirmedBuffer \(|confirmed_buffer::(?!published\b|relied \()|ConfirmedDeviceBuffer|userConfirmed/.test(s)));
check('published-before-the-caller-learns', /~Publish\(\) \{ published\.store \(b\.identity\(\)\); \}/.test(entry));
check('menu-routes-and-ticks', /\{ deviceBufferMenuFirst, deviceBufferLastChoiceAction, MenuRoute::deviceBuffer \}/.test(menu)
  && sizes.includes('confirmedChoices[i] == device.confirmed') && (/if \(pair != safe->processorRef\.restoreOrPairTicket\(\)\s*\|\| ! safe->processorRef\.confirmDeviceBuffer \(frames, bufferOffer\)\)/.test(menu))
  && menu.includes('Could not confirm the device buffer.'));
check('project-remembers-but-never-confirms', state.includes('"device_buffer_last_choice"')
  && state.includes('rememberDeviceBuffer (') && !state.includes('confirmDeviceBuffer'));
check('japanese-rows', ['Device buffer for AUTO and SIGNAL', 'Choose the buffer size set in the DAW audio settings.',
  'Confirm the last choice', 'Could not confirm the device buffer. Keep the DAW stopped and active, then choose again.']
  .every(s => ja.includes(`{ "${s}",`) || ja.includes(`{ "${s}",\n`)));
const table = q.slice(q.indexOf('const APPROVED_FAMILIES'), q.indexOf('/// Non-RT only.'));
// Every shipped row names its platform, except the first Logic AU row. A row needs a judged U07 series.
const families = [...table.matchAll(/family: HostFamily::(\w+),/g)].map(m => m[1]);
check('shipped-table-names-each-platform', families.length >= 1 && families[0] === 'LogicPro'
  && (table.match(/platform: None,/g) || []).length === 1
  && (table.match(/platform: Some \(|platform: Some\(/g) || []).length === families.length - 1);
check('platform-row-needs-canonical-daw', q.includes('platform.admits(host)') && q.includes('canonical_executable(self.family, platform, host.executable)')
  && q.includes('return self.platform.is_none() && exact.matches(host);'));
const cap = F('crates/kirin_hypha_ffi/src/measure_product_capture.rs');
check('offer-only-with-a-shipped-row', ctl.includes('&& kirin_hypha_product_family_open_v1 (reinterpret_cast<const std::uint8_t*> (&h),')
  && /#if ! KIRIN_HYPHA_PRE_DISPLAY \/\/ POST only/.test(ctl)
  && /#\[no_mangle\]\npub unsafe extern "C" fn kirin_hypha_product_family_open_v1\(host: \*const u8, bytes: u32\) -> u8/.test(cap)
  && cap.includes('qualification::family_row_open(') && q.includes('pub fn family_row_open(host: ExactHost<\'_>, wrapper: Wrapper) -> bool'));
console.log(JSON.stringify({ n, fail })); process.exitCode = fail.length ? 1 : 0;
