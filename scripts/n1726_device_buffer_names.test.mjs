// The DAW setting names on screen and in the manual come from this one list.
import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';

const read = (path) => readFileSync(new URL(`../${path}`, import.meta.url), 'utf8');
const guide = read('docs/manual/device_buffer_guide.md');
const [english, japanese] = guide.split('<a id="device-buffer-').slice(1);
const prompt = read('juce_shell/src/measure/DeviceBufferPrompt.h');
const table = read('juce_shell/src/HyphaJapaneseMeasureStops.cpp');

// screen: the English line in the code; row: the manual's row; en and ja: what both must say;
// also: the English name a two-line Japanese screen has no room for, kept in the manual.
const daws = [
  { screen: "Cubase's", row: 'Cubase', en: ['Studio Setup'], ja: ['スタジオ設定', 'Studio Setup'] },
  { screen: "Studio Pro's", row: 'Studio Pro / Studio One', en: ['Device Buffer Size', 'Audio Setup'],
    ja: ['オーディオ設定', 'デバイスバッファーサイズ'], also: ['Audio Setup', 'Device Buffer Size'] },
  { screen: "Sonar/Cakewalk's", row: 'Cakewalk/Sonar', en: ['Driver Settings'],
    ja: ['「編集」', '「環境設定」', '「オーディオ」', '「デバイスの設定」'], also: ['Driver Settings'] },
  { screen: "Pro Tools'", row: 'Pro Tools', en: ['H/W Buffer Size', 'Playback Engine'],
    ja: ['プレイバックエンジン', 'H/Wバッファサイズ'], also: ['Playback Engine', 'H/W Buffer Size'] },
  { screen: "Live's", row: 'Live', en: ['Audio'], ja: ['環境設定', 'Audio'] },
  { screen: 'Bitwig Studio', row: 'Bitwig', en: ['Block size', 'Settings'], ja: ['Block size', 'Settings'] },
];

test('the screen and the manual name each DAW setting the same way', () => {
  for (const daw of daws) {
    const line = prompt.split('\n').find((l) => l.includes('return "Check') && l.includes(daw.screen));
    assert.ok(line, daw.row);
    const source = line.slice(line.indexOf('"') + 1, line.indexOf('\\n'));
    const entry = table.split('\n').find((l) => l.includes(`{ "${source}\\n`));
    assert.ok(entry, `${daw.row} Japanese`);
    const shown = entry.slice(entry.indexOf('u8"') + 3, entry.indexOf('\\n', entry.indexOf('u8"')));
    const row = (part) => part.split('\n').find((l) => l.startsWith(`| ${daw.row}`)).replaceAll('*', '');
    for (const name of daw.en) {
      assert.ok(source.includes(name), `${daw.row} screen en ${name}`);
      assert.ok(row(english).includes(name), `${daw.row} manual en ${name}`);
    }
    for (const name of daw.ja) {
      const word = name.replace(/[「」]/g, '');
      assert.ok(shown.includes(word), `${daw.row} screen ja ${word}`);
      assert.ok(row(japanese).includes(word), `${daw.row} manual ja ${word}`);
    }
    for (const name of daw.also ?? []) assert.ok(row(japanese).includes(name), `${daw.row} manual ja ${name}`);
  }
});
