import { readFileSync } from 'node:fs';
import { execFileSync } from 'node:child_process';
import test from 'node:test';
import assert from 'node:assert/strict';

const root = new URL('../../../', import.meta.url);
const read = (path) => readFileSync(new URL(path, root), 'utf8');
const previous = process.env.OLD === '1';
const docs = file => previous ? execFileSync('git', ['show', ':' + file], {encoding: 'utf8', cwd: root}) : read(file);
const english = docs('docs/manual/reference.md');
const japanese = docs('docs/manual/reference.ja.md');
const englishSection = english.split('**If APP comparison stops unexpectedly**')[1]?.split('**Level matching.**')[0] ?? '';
const japaneseSection = japanese.split('## 比較が途中で止まったら')[1]?.split('[英語の詳細手順]')[0] ?? '';
const translations = read('juce_shell/src/HyphaJapaneseReference.cpp');

test('both manuals distinguish the six existing normal situations', () => {
    assert.equal(englishSection.split('**Additional APP notices**')[0].match(/^\| (?!-)/gmu)?.length, 7); // heading row and six situations
    assert.equal(japaneseSection.split('**その他のAPPの案内**')[0].match(/^\| (?!-)/gmu)?.length, 7);
    assert.ok(englishSection.includes('A timeout does not identify what caused it.'));
    assert.ok(japaneseSection.includes('時間切れだけでは原因は分かりません'));
});

test('follow-up waits for actual DAW audio, not a status badge', () => {
    assert.match(englishSection, /normal output to actually return/);
    assert.match(englishSection, /does not mean it has returned/);
    assert.match(japaneseSection, /通常の音が実際に戻るまで/);
    assert.match(japaneseSection, /待機表示は復帰完了ではありませ/);
    assert.match(japaneseSection, /APP\*\*を押せるようになってから/);
});

test('stable UI labels come from the unchanged current catalog', () => {
    const keys = ['Waiting for DAW output','Ending comparison.','The selected app closed.',
        'The Mac output device changed.','Windows audio output disconnected.'];
    for (const label of keys) {
        const found = [...translations.matchAll(/\{ "([^"\n]+)", u8"([^"\n]+)" \}/gu)].find(hit => hit[1] === label);
        assert.ok(found, label);
        assert.ok(englishSection.includes(label), label);
        assert.ok(japaneseSection.includes(found[2]), found[2]);
    }
});

test('no cause is invented for an end without a reason', () => {
    assert.match(englishSection, /without a more specific reason.*Do not assume why/);
    assert.match(japaneseSection, /理由が表示されず.*原因は断定できません/);
    assert.doesNotMatch(englishSection, /it must be|guaranteed/i);
    assert.doesNotMatch(japaneseSection, /必ず戻る|故障確定/u);
});
