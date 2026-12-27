import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { test } from 'node:test';

const read = name => readFileSync(new URL('../docs/' + name, import.meta.url), 'utf8');
const [en,ja]=['manual/measure_stopped.md','manual/measure_stopped.ja.md'].map(read);
const part=(text,start,end) => text.split(start,2)[1]?.split(end,1)[0] ?? '';

test('REAPER evidence and playback fallback only within the ordinary REAPER section', () => {
  const re = part(en,'## REAPER','## Cubase');
  const rj = part(ja,'## REAPER','## Cubase');
  assert.match(re,/REAPER on Windows \(VST3\) can also start AUTO and SIGNAL while stopped/);
  assert.match(re,/do not play audio to start AUTO or SIGNAL.*MEASURE → SOUND/);
  assert.match(rj,/WindowsのREAPER（VST3）でも、停止中のAUTO・SIGNALを始められます/);
  assert.match(rj,/再生してAUTOやSIGNALの開始を試さないようにします.*MEASURE → SOUND/);
});

test('Studio Pro has separate device, single-role and ordinary-run boundaries', () => {
  const se = part(en,'## Studio Pro / Studio One','## Sonar');
  const sj = part(ja,'## Studio Pro／Studio One','## Sonar');
  assert.match(se,/a visible device-buffer value or a POST signal does not establish that PRE and POST processed the same stopped interval/);
  assert.match(se,/Before starting a new run.*the new run has not begun.*MEASURE → SOUND/);
  assert.match(sj,/POSTに信号が届くことだけでは、停止中にPREとPOSTが同じ区間を処理したとは分かりません/);
  assert.match(sj,/新しい測定開始前に.*その回の測定はまだ始まっていません.*MEASURE → SOUND/);
});
