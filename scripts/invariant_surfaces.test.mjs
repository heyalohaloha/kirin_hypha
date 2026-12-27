import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync, readdirSync } from 'node:fs';

const source = path => readFileSync(new URL('../juce_shell/' + path, import.meta.url), 'utf8');
const compact = text => text.replace(/\/\/[^\n]*/g, '').replace(/\s+/g, '');

const displayFiles = readdirSync(new URL('../juce_shell/src/pre_display/', import.meta.url))
  .filter(name => /\.(?:cpp|h)$/.test(name)).sort();

test('PRE display uses shared transport and matches the addressed role', () => {
  const cmake = source('CMakeLists.txt').replace(/#[^\n]*/g, '');
  const plugin = cmake.match(/function\(add_kirin_plugin\b([\s\S]*?)endfunction\(\)/);
  assert.ok(plugin);
  const shared = [];
  let depth = 0;
  for (const [, op, args] of plugin[1].matchAll(/^\s*(if|endif|target_sources)\s*\(([^)]*)\)/gim)) {
    if (op === 'if') ++depth;
    if (op === 'endif') --depth;
    if (op === 'target_sources' && depth === 0 && /^\s*\$\{TARGET\}\s+PRIVATE/.test(args))
      for (const [, name] of args.matchAll(/src\/pre_display\/(\w+\.cpp)/g)) shared.push(name);
  }
  assert.ok(shared.includes('PreDisplayController.cpp') && shared.includes('PreDisplayProjection.cpp'));
  assert.deepEqual(shared.sort(), displayFiles.filter(file => file.endsWith('.cpp')));
  for (const role of ['PRE', 'POST']) assert.ok(cmake.includes('add_kirin_plugin(KirinHypha' + role + ' '));
  assert.match(plugin[1], /target_compile_definitions\(\$\{TARGET\} PRIVATE KIRIN_HYPHA_GUIDE_TRANSPORT=1\)/);
  const binding = compact(source('src/PluginProcessorGuideTransport.cpp'));
  assert.ok(binding.includes('displayIdentity.role=role==Role::Post?hypha::pre_display::GuideTargetRole::post:hypha::pre_display::GuideTargetRole::pre;'));
  const repository = compact(source('src/pre_display/PreDisplayRepository.cpp'));
  assert.ok(repository.includes('expectedVersion=post?"3.0":"2.0";'));
  assert.ok(repository.includes('parsed.targetRole!=identity.role'));
  const ack = compact(source('src/pre_display/PreDisplayPresence.cpp'));
  assert.ok(ack.includes('identity.role!=guide.targetRole))'));
  assert.ok(ack.includes('receipt.runtimeInstanceId.isNotEmpty()&&identity.role!=receipt.targetRole'));
});

test('PRE display sources and headers exclude unrelated role and recording includes', () => {
  assert.ok(displayFiles.length > 0);
  for (const file of displayFiles)
    assert.doesNotMatch(source('src/pre_display/' + file),
      /^\s*#\s*include\s+["<][^">]*(?:Trace|Watch|Record|Pairing|Post)/im, file);
});

test('guide emphasis follows the section or cue without blinking or glow', () => {
  const editor = compact(source('src/PluginEditorObservatory.cpp'));
  assert.ok(editor.includes('observatoryView.setGuide(display.primary,detail,display.sectionActive||display.cueActive);'));
  const view = compact(source('src/HyphaObservatoryView.cpp'));
  assert.ok(view.includes('guideEmphasized=emphasized;'));
  assert.ok(view.includes('guideButton.setToggleState(guideEmphasized,juce::dontSendNotification);'));
  const guide = view.split('voidView::setGuide(')[1].split('voidView::setHistory(')[0];
  const button = compact(source('src/HyphaObservatoryButton.cpp')).split('voidButton::paintButton(')[1];
  assert.ok(guide.includes('guideEmphasized=false;') && button.includes('getToggleState()'));
  assert.doesNotMatch(guide + button, /blink|flash|glow|pulse|startTimer|getMillisecondCounter|sin\(|setAlpha\(/i);
  assert.doesNotMatch(view, /guideButton\.(?:setAlpha|startTimer|setComponentEffect)\(/);
});

test('guide receipt never publishes section or cue emphasis', () => {
  const receipt = source('src/pre_display/PreDisplayPresence.cpp');
  assert.doesNotMatch(receipt, /setProperty\s*\(\s*"(?:section_active|cue_active|sectionActive|cueActive)"/);
});

test('disabled POST actions give a reason during recording', () => {
  const footer = compact(source('src/HyphaObservatoryViewFooter.cpp'));
  assert.ok(footer.includes('unavailable::set(localBlindButton,!recordActive,"FinishRecordbeforePRE/POSTBlind")'));
  assert.ok(footer.includes('localBlindButton.setTooltip(blindHelp)'));
  assert.ok(footer.includes('recordActive?i18n::tr("FinishRecordbeforePRE/POSTBlind")'));
  assert.ok(footer.includes('unavailable::set(*entry,liveCompareState.entryEnabled,liveCompareState.entryRefusal)'));
});

test('record values use two absolute session facts and four selectable deltas', () => {
  const body = compact(source('src/HyphaObservatoryMetrics.cpp')).split('View::paintRecordDisplay(')[1];
  const values = body.match(/std::array<double,6>values\{([^}]+)\}/);
  assert.ok(values);
  assert.deepEqual(values[1].split(','), [
    'hasDelta?(shortTerm?delta.lufs_s:delta.lufs):(shortTerm?measure.lufs_s:measure.lufs_m)',
    'hasDelta?delta.psr:measure.psr', 'session.max_true_peak', 'session.lufs_i',
    'hasDelta?delta.crest:measure.crest', 'hasDelta?delta.sharpness:measure.sharpness',
  ]);
});

test('information shows the format, OS and source state for both roles', () => {
  const menu = compact(source('src/PluginEditorInformation.cpp')).split('::informationMenu(){')[1];
  const common = menu.split('if(isPost)')[0];
  for (const fact of ['plugin_format::name(processorRef.wrapperType)', 'operatingSystem()',
    'toString(system.line)', 'HYPHA_SOURCE_ID', 'HYPHA_SOURCE_STATE']) {
    assert.ok(common.includes(fact), fact);
  }
});

const rust = file => compact(readFileSync(new URL('../crates/kirin_measure/src/' + file, import.meta.url), 'utf8'));

test('missing or stale PRE logs a warning after the liveness check', () => {
  assert.ok(rust('io_thread_post.rs').includes('constPRE_LIVENESS_STALE_SECS:u64=60;'));
  const poll = rust('io_thread_post_liveness.rs').split('fnpoll_latched_pre_liveness(')[1].split('pub(super)fn')[0];
  assert.ok(poll.includes('if!record_sm.is_recording(){return;}'));
  assert.ok(poll.includes('age.as_secs()>PRE_LIVENESS_STALE_SECS'));
  assert.ok(poll.includes('None=>true,};ifstale{log::warn!('));
  assert.doesNotMatch(poll, /exit_record|mark_released/);
});

test('pending acknowledgement timeout logs a warning', () => {
  const signal = rust('record_signal.rs');
  assert.ok(signal.includes('constACK_TIMEOUT_SECONDS:i64=30;'));
  assert.ok(signal.includes('now.signed_duration_since(t).num_seconds()>timeout_secs'));
  const poll = rust('io_thread_post_liveness.rs').split('fnpoll_ack_timeout_with_base(')[1].split('pub(super)fn')[0];
  assert.ok(poll.includes('ifsignal.status!=SignalStatus::Pending{return;}'));
  assert.ok(poll.includes('if!record_signal::is_timed_out(&signal,now,ACK_TIMEOUT_SECONDS){return;}log::warn!('));
  assert.doesNotMatch(poll, /exit_record|mark_released/);
});
