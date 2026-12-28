import {readFileSync} from 'node:fs';
import {test} from 'node:test';
import assert from 'node:assert/strict';

const read = path => readFileSync(new URL('../' + path, import.meta.url), 'utf8');
const flags = /\b(LogicPro|Cubase|Reaper|ProTools|StudioPro|Cakewalk|AbletonLive|Bitwig):(Au|Vst3|Aax):(mac|win)\b/;
function liveApprovals(source) {
    const list = source.replace(/\/\/[^\n]*/g, '').split('const APPROVED_FAMILIES:')[1]?.split('];')[0];
    assert.ok(list, 'Rust approval array exists');
    const rows = [...list.matchAll(/ApprovedFamily\s*\{([\s\S]*?)\}/g)].map(([, row]) => {
        const family = row.match(/\bfamily:\s*HostFamily::(\w+)/)?.[1];
        const wrapper = row.match(/\bwrapper:\s*Wrapper::(\w+)/)?.[1];
        const os = /HostPlatform::Windows|os_build:\s*"Windows /.test(row) ? 'win'
            : /HostPlatform::MacOs|os_build:\s*"macOS /.test(row) || family === 'LogicPro' && wrapper === 'Au' ? 'mac' : null;
        const id = [family, wrapper, os].join(':');
        assert.match(id, flags, 'explicit documented host, format and platform');
        return id;
    });
    assert.equal((list.match(/family:\s*HostFamily::/g) ?? []).length, rows.length);
    return new Set(rows);
}
function writtenApprovals(doc) {
    const out = new Map();
    for (const line of doc.split('\n').filter(line => line.includes('<!-- stopped-u07:'))) {
        const m = line.match(/<!-- stopped-u07:([A-Za-z]+:[A-Za-z0-9]+:(?:mac|win)) (recorded|unqualified) -->$/);
        assert.ok(m, line);
        const [, id, status] = m;
        assert.match(id, flags);
        assert.equal(out.has(id), false, 'duplicate row ' + id);
        assert.match(line, status === 'recorded' ? /\| Start offered \/ 開始できます \| (?:In the support table \/ 対応表の組|Checking \/ 確認中)/
            : /\| Start unavailable \/ 開始できません \| Stopped measurement cannot start with this DAW and format\. For playback measurements, choose SOUND\. \/ このDAWと形式では停止測定を開始できません。再生中に測る場合はSOUNDを選択します。/);
        out.set(id, status);
    }
    assert.ok(out.size >= 16);
    return out;
}
function agree(source, doc) {
    const approved = liveApprovals(source), written = writtenApprovals(doc);
    assert.deepEqual(new Set([...written].filter(([, v]) => v === 'recorded').map(([k]) => k)), approved);
    for (const [key, status] of written) if (status === 'unqualified') assert.ok(!approved.has(key));
}
const source = read('crates/kirin_measure/src/measure_probe_qualification.rs');
const docs = read('docs/manual/screen_and_keys.md');

test('actual bilingual host rows match the current Rust approval families, not current-build device outcomes', () => {
    agree(source, docs);
    assert.match(docs, /does not establish a result for this version/);
    assert.deepEqual(docs.split('\n').filter(l => l.includes('| Checking / 確認中 |')).map(l => l.match(/stopped-u07:(\S+)/)[1]).sort(),
        []);
    assert.match(docs, /Pro Tools \/ macOS AAX[^\n]*Start offered[^\n]*In the support table[^\n]*stopped-u07:ProTools:Aax:mac recorded/);
});
test('inventing a documented admission, duplicate, or misleading label is rejected', () => {
    const id = 'Cubase:Vst3:mac';
    const row = docs.split('\n').find(line => line.includes('stopped-u07:' + id));
    assert.throws(() => agree(source, docs.replace(row, row.replace('unqualified','recorded')
        .replace('Start unavailable / 開始できません','Start offered / 開始できます')
        .replace('Stopped measurement cannot start with this DAW and format. For playback measurements, choose SOUND. / このDAWと形式では停止測定を開始できません。再生中に測る場合はSOUNDを選択します。','In the support table / 対応表の組'))));
    assert.throws(() => agree(source, docs + '\n' + row + '\n'));
    assert.throws(() => agree(source, docs.replace('開始できます | In the support table','開始できます | Verified on this build')));
});
test('a missing review row for an existing recorded route is rejected', () => {
    const row = docs.split('\n').find(line => line.includes('stopped-u07:Cubase:Vst3:win recorded'));
    assert.ok(row);
    assert.throws(() => agree(source, docs.replace(row + '\n', '')));
});
test('physical VU, retail AAX, live APP/BLIND and path-save limits remain separate', () => {
    assert.match(read('docs/manual/watch.md'), /thresholds are physical QA targets, not verified performance claims/);
    assert.match(read('docs/manual/watch.md'), /Additional paints with the same sample do not count/);
    assert.match(read('docs/manual/reference.md'), /verify received audio, audible switching, and the return to the same DAW/);
    assert.match(read('docs/manual/blind.md'), /not proof of live audition in every host/);
    assert.match(read('docs/manual/installation.md'), /Developer build.*does not establish signed retail availability/);
    assert.match(read('docs/release/1.1.60-site-copy.md'), /Windows long-path handling is limited to the documented result-save route/);
    assert.match(read('docs/release/1.1.60-site-copy.md'), /送信設定からは確認できません/);
});
test('both Native CTest and lightweight listings select the test', () => {
    assert.match(read('juce_shell/cmake/NativeStorageGuard.cmake'), /add_test\(NAME kirin_public_candidate_claims COMMAND.+--test\s+".*n1306_public_claims\.test\.mjs"\)/);
    assert.ok(read('scripts/test_lightweight_contract.sh').split('\n')[18].endsWith(' scripts/n1306_public_claims.test.mjs'));
});


test('navigation points directly to recorded routes rather than setup, and Start remains conditional', () => {
    for (const name of ['measure_stopped.ja.md', 'measure_stopped.md']) {
        const doc = read('docs/manual/' + name);
        assert.equal(doc.split('\n')[4].split('#stopped-measurement-by-host').length, 2);
    }
    const readme = read('README.md');
    assert.match(readme, /press Start only when it is available for the current route/);
    assert.match(readme, /現在の経路で［開始］が有効な場合にだけ押します/);
    assert.match(docs, /next action \(not results on this version\)/);
    assert.match(docs, /この版の停止測定と次の操作（実機合否とは別）/);
});

test('Japanese and English APP and connected-display claims keep the same bounds', () => {
    const [ja, en] = read('docs/release/1.1.60-site-copy.md').split('## English');
    assert.match(ja, /この端末の別のアプリで再生中の対応音声を、受音できた場合に比較/);
    assert.match(en, /supported audio playing in another app on this device, once it receives that audio/);
    assert.match(ja, /確認範囲と未確認事項[^\n]*送信設定からは確認できません/);
    assert.match(en, /Verification scope and limits[^\n]*Sender settings alone do not verify display performance/);
    const watch = read('docs/manual/watch.md');
    assert.match(watch, /theoretical block-end limits, not measured delivery or display rates/);
    assert.match(watch, /送信や画面で達成した頻度ではありません/);
    const notes = read('docs/release/1.1.60-notes-draft.md');
    assert.match(notes, /新しい点が毎秒30回以上、音から針の反応まで100 ms以下/);
    assert.match(notes, /at least 30 fresh updates per second and no more than 100 ms from audio to needle are hardware test targets, not measured performance/);
});


test('the user guide uses plain states and the same five steps in both languages', () => {
    assert.doesNotMatch(docs, /Not qualified|未認定|既存認定|Kirin OS readback/);
    const guide = read('docs/manual/user_guide_index.md');
    const en = guide.split('### English\n')[1].split('### 日本語\n')[0];
    const ja = guide.split('### 日本語\n')[1].split('If a control')[0];
    for (const section of [en, ja]) {
        assert.equal([...section.matchAll(/^([1-5])\. /gm)].map(m => m[1]).join(''), '12345');
        for (const button of ['PRE Kirin Hypha','POST Kirin Hypha','LISTEN','MENU','MATCH','END'])
            assert.ok(section.includes(`**${button}**`), button);
    }
    assert.ok(en.includes('**PRE connection**') && ja.includes('**PREとの接続**'));
    const menus = read('juce_shell/src/HyphaJapaneseMenus.cpp');
    assert.ok(menus.includes('{ "PRE connection", u8"PREとの接続" }'));
    assert.match(guide,/現在のDAWと形式で使えない機能が、この案内だけで有効になることはありません/);
});
