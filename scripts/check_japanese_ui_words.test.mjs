import assert from 'node:assert/strict';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import test from 'node:test';
import { fileURLToPath } from 'node:url';
import { audit, findings, isLabel, pairFindings } from './check_japanese_ui_words.mjs';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');

test('今の画面の日本語は決まりどおり', () => {
  assert.deepEqual(audit(root), []);
});

test('口語の形は釦でも文でも落ちる', () => {
  for (const text of ['PREを選ぶ', '印を消す', '測り直します', 'もう一度確かめます。', '図を出せません。',
    '音の大きさ', 'くわしく', 'いちばん大きい所', '使えるPREがありません', '再生を止めてください。'])
    assert.notDeepEqual(findings(text), [], text);
});

test('仕事の道具の言い方は通る', () => {
  for (const text of ['PREを選択', '入力信号がありません。', '再測定します', '比較試聴', '取り消せます。',
    '操作できません', '測定限界', '地図'])
    assert.deepEqual(findings(text), [], text);
});

test('「もう一度」「まだ」は文ではよく、札では落ちる', () => {
  assert.equal(isLabel('もう一度試せます。'), false);
  assert.deepEqual(findings('もう一度試せます。'), []);
  assert.notDeepEqual(findings('もう一度MATCH'), []);
  assert.notDeepEqual(findings('まだ'), []);
});

test('source に口語の形を入れると場所を示して落ちる', () => {
  const copy = fs.mkdtempSync(path.join(os.tmpdir(), 'hypha-words-'));
  try {
    fs.mkdirSync(path.join(copy, 'juce_shell', 'src'), { recursive: true });
    fs.mkdirSync(path.join(copy, 'juce_shell', 'tools'), { recursive: true });
    fs.mkdirSync(path.join(copy, 'scripts'), { recursive: true });
    fs.writeFileSync(path.join(copy, 'scripts', 'japanese_ui_words_kept.tsv'), '');
    fs.writeFileSync(path.join(copy, 'juce_shell', 'src', 'HyphaJapaneseBroken.cpp'),
      '{ "Choose PRE", u8"PREを選ぶ" },\n');
    const errors = audit(copy);
    assert.equal(errors.length, 1);
    assert.match(errors[0], /HyphaJapaneseBroken\.cpp:1: 「選ぶ」は「選択」/);
  } finally {
    fs.rmSync(copy, { recursive: true, force: true });
  }
});

test('理由の無い例外と使っていない例外は落ちる', () => {
  const copy = fs.mkdtempSync(path.join(os.tmpdir(), 'hypha-words-'));
  try {
    fs.mkdirSync(path.join(copy, 'juce_shell', 'src'), { recursive: true });
    fs.mkdirSync(path.join(copy, 'juce_shell', 'tools'), { recursive: true });
    fs.mkdirSync(path.join(copy, 'scripts'), { recursive: true });
    const kept = path.join(copy, 'scripts', 'japanese_ui_words_kept.tsv');
    fs.writeFileSync(kept, '使い方\n');
    assert.throws(() => audit(copy), /理由が無い/);
    fs.writeFileSync(kept, '使い方\t名詞\n');
    assert.match(audit(copy)[0], /使っていない例外/);
  } finally {
    fs.rmSync(copy, { recursive: true, force: true });
  }
});

test('英語に有る DAW 名が日本語に無いと落ちる', () => {
  const errors = pairFindings([{ english: 'Cubase buffer unverified.', text: 'バッファを確認していません。', where: 'a' }]);
  assert.equal(errors.length, 1);
  assert.match(errors[0], /Cubase/);
  assert.equal(pairFindings([{ english: 'Cubase buffer unverified.', text: 'Cubaseのバッファを確認していません。', where: 'a' }]).length, 0);
});

test('句点の有無だけが違う文が 2 つあると落ちる', () => {
  const errors = pairFindings([
    { english: 'No input', text: '入力信号がありません', where: 'a' },
    { english: 'There is no input.', text: '入力信号がありません。', where: 'b' },
  ]);
  assert.equal(pairFindings([
    { english: 'No input', text: '入力信号がありません', where: 'a' },
    { english: 'No input.', text: '入力信号がありません。', where: 'b' },
  ]).length, 0);
  assert.match(errors[0], /句点の有無だけ/);
});
