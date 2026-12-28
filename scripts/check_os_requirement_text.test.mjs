import { readFileSync } from 'node:fs';
import test from 'node:test';
import assert from 'node:assert/strict';

const read = file => readFileSync(new URL('../juce_shell/src/' + file, import.meta.url), 'utf8');

// The plug-in installs on macOS 12, but Logic AU and native Pro Tools read the
// device buffer for AUTO and SIGNAL through a macOS 14.2 API. An older macOS
// must hear that, not a request to change a DAW buffer size it cannot fix.
test('AUTO and SIGNAL on a macOS older than 14.2 name the OS, not the buffer', () => {
  const controller = read('signal/ProductControllerObserve.h');
  const buffer = read('signal/HostBuffer.cpp');
  const layout = read('measure/MeasureLayout.h');
  const japanese = read('HyphaJapaneseObservatory.cpp') + read('HyphaJapaneseMeasureStops.cpp');
  assert.match(buffer, /"Logic Pro"[\s\S]*__builtin_available \(macOS 14\.2, \*\)\) return coreAudioDevice/);
  assert.match(controller, /reason = "BLOCKED BUFFER";\s*#if JUCE_MAC[\s\S]*__builtin_available \(macOS 14\.2, \*\)\) \{\}\s*else if \(\(h\.wrapper == 1 && logicAuName \(juce::String::fromUTF8 \(h\.executable\)\)\)[\s\S]*h\.wrapper == 3 && juce::String::fromUTF8 \(h\.executable\) == "Pro Tools"\)\) reason = "BLOCKED OS";\s*#endif\s*(?:\/\/[^\n]*\n\s*)*#if JUCE_WINDOWS/);
  // The OS reason must be chosen before the buffer read, which returns early.
  assert.ok(controller.indexOf('reason = "BLOCKED OS"') < controller.indexOf('readHostBuffer (h, nativeHostContext.reaper'));
  const english = 'Needs macOS 14.2 or later.\\nCheck About This Mac before Start.';
  assert.match(layout, new RegExp('if \\(code == "BLOCKED OS"\\) return "' + english.replace(/\\/g, '\\\\').replace(/\./g, '\\.') + '";'));
  const row = japanese.split('\n').find(line => line.includes('"' + english + '"'));
  assert.match(row ?? '', /u8"この測定にはmacOS 14\.2以降が必要\\n「このMacについて」で現在のmacOSを確認"/);
  assert.doesNotMatch(row ?? '', /SOUND/);
});
