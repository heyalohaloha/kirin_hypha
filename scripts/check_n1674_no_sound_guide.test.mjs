import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import test from 'node:test';

const disk = (file) => readFileSync(new URL(`../docs/manual/${file}`, import.meta.url), 'utf8');
const all = disk('no_sound.md');
const index = disk('host_feature_index.md');
const [start, ja] = all.split('<a id="no-sound-ja"></a>');
const en = start.split('<a id="no-sound-en"></a>')[1];

test('the host index points to both stable guide anchors', () => {
  for (const id of ['no-sound-en', 'no-sound-ja']) {
    assert.ok(index.includes(`(no_sound.md#${id})`));
    assert.ok(all.includes(`<a id="${id}"></a>`));
  }
  assert.deepEqual([...en.matchAll(/^([1-4])\. /gm)].map((m) => m[1]), ['1','2','3','4']);
  assert.deepEqual([...ja.matchAll(/^([1-4])\. /gm)].map((m) => m[1]), ['1','2','3','4']);
});

test('STOP, pending input and a change of screen are not audible return', () => {
  assert.match(en, /elapsed time is not confirmation/);
  assert.match(en, /Waiting for DAW output,” return is not confirmed/);
  assert.match(en, /changed heading does not confirm sound/);
  assert.match(en, /do not assume that Hypha muted anything/);
  assert.match(ja, /時間が経ったことだけでは、音が戻ったとは判断できません/);
  assert.match(ja, /DAW の出力を確認中」は、復帰を確認できていない/);
  assert.match(ja, /見出しが変わったりしただけでは、音が戻ったことになりません/);
  assert.match(ja, /案内がない場合に、Hyphaが消音したとは判断できません/);
});

test('different-route sound is not a positive, and the current screen can still give a next action', () => {
  assert.match(en, /Keep playback stopped when the notice asks/);
  assert.match(en, /when it is available/);
  assert.match(en, /through the same POST/);
  assert.match(en, /different track does not confirm this path/);
  assert.match(ja, /停止を求める案内が出ている間は、再生を止めたまま/);
  assert.match(ja, /「比較を終了（DAWに戻る）」が使える場合/);
  assert.match(ja, /同じPOSTで、DAWの音を確認/);
  assert.match(ja, /別のトラックから聞こえる音では、この経路の復帰を確認できません/);
});
