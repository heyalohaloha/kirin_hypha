import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import test from 'node:test';
const files=['README.md','docs/manual/what_it_measures.md','docs/release/1.1.60-notes-draft.md'];
for (const f of files) test(f+' keeps ITU evidence to file I',()=>{
    const rows=readFileSync(new URL('../'+f,import.meta.url),'utf8').split('\n')
        .filter(s=>s.includes('BS.2217-2'));
    const audit=rows.join('\n');
    assert.match(audit,/file-based Integrated Loudness \(I\) on all 19 official/);
    assert.match(audit,/モノ・ステレオ19本.*ファイル積分ラウドネス（I）/);
    // 公開の文の下書きは、内部の版の番号を書かない（v392-83）。
    if (!f.endsWith('notes-draft.md')) assert.match(audit,/64745d0e/);
    assert.match(audit,/±0.1 LKFS/);
    // 打ち消しの断り（公開の文が必ず添える 1 文）だけは、禁じた言葉から外して見る。
    const claims=audit.replace(/今回のDAW実機検証や公式認証ではありません。/g,'')
        .replace(/This is not a current DAW result or official certification\./g,'');
    assert.doesNotMatch(claims,/\b(?:certified|compliant|68|87|DAW|surround)\b|全機能|全項目|認証|規格適合/i);
});

test('published I rows cover every official case once with the correct signed difference', () => {
  const read = path => readFileSync(new URL('../'+path, import.meta.url), 'utf8');
  const source = read('crates/kirin_measure/tests/itu_bs2217_reference.rs');
  const evidence = read('docs/release/1.1.60-measurement-evidence.md');
  const cases = [...source.matchAll(/id: "([^"]+)",[^}]*?expected_lkfs: (-?[\d.]+)/g)];
  const rows = [...evidence.matchAll(/^\| `([^`]+)` \| [12]ch \| (-?[\d.]+) \| (-?[\d.]+) \| ([+-][\d.]+) \|$/gm)];
  assert.equal(cases.length,19);
  assert.deepEqual(rows.map(r => r[1]).sort(),cases.map(c => c[1]).sort());
  for (const [,id,expected,actual,delta] of rows) {
    assert.equal(Number(expected),Number(cases.find(c => c[1] === id)[2]),id);
    assert.ok(Math.abs(Number(actual)-Number(expected)) <= 0.10000001,id);
    assert.ok(Math.abs(Number(actual)-Number(expected)-Number(delta)) < 0.000001,id);
  }
});
