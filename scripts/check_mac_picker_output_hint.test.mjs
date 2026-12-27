import fs from 'node:fs';
import assert from 'node:assert/strict';
import test from 'node:test';
const source = n => fs.readFileSync(new URL('../'+n, import.meta.url),'utf8');
test('CoreAudio running is a picker hint, not evidence of playback, received samples or successful comparison', () => {
  const ui = source('juce_shell/tools/app_compare_mac/ProductPickerSheet.h');
  const jp = source('juce_shell/tools/app_compare_mac/ja.lproj/Localizable.strings');
  assert.equal((ui.match(/NSLocalizedString\(@"Audio output active", nil\)/g)||[]).length, 2);
  assert.ok(!ui.includes('NSLocalizedString(@"Playing"'));
  assert.ok(jp.includes('"Audio output active" = "音声出力あり（受信は未確認）";'));
});
