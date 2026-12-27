import { readFileSync } from 'node:fs';
import { execFileSync } from 'node:child_process';
import assert from 'node:assert/strict';
import test from 'node:test';

const root = new URL('../../../', import.meta.url);
const previous = process.env.OLD === '1';
const doc = name => previous ? execFileSync('git', ['show', ':docs/manual/' + name], {cwd: root, encoding: 'utf8'})
    : readFileSync(new URL('docs/manual/' + name, root), 'utf8');
const en = doc('reference.md').split('**If you stop the DAW while using B, C or V.**')[1]?.split('## Compare your mix')[0] ?? '';
const ja = doc('reference.ja.md').split('## B・C・VやLISTENで再生を止めたとき')[1] ?? '';
const listen = doc('live_compare.md');
const source = readFileSync(new URL('juce_shell/tests/ReferencePlaybackWaitTextTest.h', root), 'utf8');

test('ordinary stopped and unavailable POST are distinct and use source labels in both languages', () => {
    for (const label of ['DAW STOPPED / PLAY DAW', 'WAITING FOR POST / CHECK PLAYBACK']) {
        assert.ok(source.includes(label) && en.includes(label), label);
    }
    for (const label of ['DAWは停止中', 'POSTの処理を待機中']) {
        assert.ok(source.includes(label) && ja.includes(label), label);
    }
    assert.ok(en.includes('not confirmation that the DAW is stopped'));
    assert.ok(ja.includes('DAWが停止したと確認した表示ではありません'));
});

test('pending playback is not proof of audio; leaving Reference is not only stopping transport', () => {
    assert.match(en, /not proof that the comparison\s+is audible/);
    assert.ok(en.includes('Leaving REFERENCE cancels pending playback'));
    assert.ok(ja.includes('比較音が出ているかは分かりません'));
    assert.ok(ja.includes('REFERENCEを閉じると待機中の再生は取り消されます'));
});

test('the separate LISTEN entry exists and returning still needs fresh PRE POST proof', () => {
    assert.match(listen, /^## LISTEN in one pass/m);
    assert.ok(listen.includes('Unverified PRE is never played'));
    assert.ok(en.includes('live_compare.md#listen-in-one-pass'));
    assert.ok(ja.includes('現在のPRE・POSTの一致が未確認ならPREは出さず、POST側のまま'));
    assert.ok(ja.includes('APPからアプリを選び直す必要はありません'));
});
