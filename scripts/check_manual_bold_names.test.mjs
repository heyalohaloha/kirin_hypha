import assert from 'node:assert/strict';
import test from 'node:test';
import { audit, findUnknown, screenNames } from './check_manual_bold_names.mjs';

const names = screenNames(['{ "Resume", u8"続きから測定" }, { u8"Up %1 dB", u8"音量を %1 dB 上げました。" }, { "A", u8"一行目\\n二行目" }']);
const unknown = text => findUnknown([{ file: 'x.md', text }], names, new Set(['x.md\t段の名']));

test('説明書の太字の名は、今の画面の字か理由つきの例外だけ', () => assert.deepEqual(audit(), []));
test('画面の字を替えた後に残った古い名を止める', () => {
  assert.deepEqual(unknown('- **続きから測る** を押す'), ['x.md:1: 続きから測る']);
  assert.deepEqual(unknown('- **続きから測定** と **MENU → 続きから測定** を押す'), []);
});
test('数の入る文・2 行の文・英語・例外は通す', () => {
  assert.deepEqual(unknown('**音量を 3.2 dB 上げました** **一行目 二行目** **LEVEL** **段の名**'), []);
  assert.deepEqual(unknown('**音量を下げました**'), ['x.md:1: 音量を下げました']);
});
