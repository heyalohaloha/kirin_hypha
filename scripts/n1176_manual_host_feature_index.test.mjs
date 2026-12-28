import {test} from "node:test";
import assert from "node:assert/strict";
import {readFileSync} from "node:fs";
const read = (f) => readFileSync(new URL("../docs/manual/" + f, import.meta.url), "utf8");

const expected = new Map([["Logic Pro", "logic"], ["REAPER", "reaper"], ["Cubase", "cubase"],
  ["Studio Pro", "studio-pro"], ["Sonar", "sonar"], ["Pro Tools", "pro-tools"],
  ["Ableton Live", null], ["Bitwig Studio", null]]);
const features = ["SOUND", "AUTO", "SIGNAL", "APP", "Record files", "Reference", "BLIND"];
const shared = ["screen_and_keys.md#measure-in-post", null, null, "live_compare.md#compare-with-audio-from-another-app",
  "record.md", "reference.md", "blind.md"];

test("all 56 host–feature cells identify documentation evidence, not a host pass", () => {
  const index = read("host_feature_index.md");
  const table = index.split("\n").filter((line) => line.startsWith("|"));
  const cells = (line) => line.split("|").slice(1, -1).map((value) => value.trim());
  assert.deepEqual(cells(table[0]), ["Host", ...features]);
  const data = table.slice(2).map(cells);
  assert.deepEqual(data.map(([host]) => host), [...expected.keys()]);
  let checked = 0;
  for (const [host, ...route] of data) {
    assert.equal(route.length, features.length, host);
    for (const [n, feature] of features.entries()) {
      const cell = route[n];
      const tag = expected.get(host);
      if (shared[n]) {
        assert.equal(cell, "Common guide only / 共通手順のみ", host + " " + feature);
        assert.ok(index.includes("(" + shared[n] + ")"));
        const [file, section] = shared[n].split("#");
        const contents = read(file);
        if (section) assert.ok(contents.toLowerCase().includes(section.replaceAll("-", " ")), shared[n]);
      } else if (!tag) {
        assert.equal(cell, "No host-specific evidence / DAW固有の根拠なし", host + " " + feature);
      } else {
        const en = "measure_stopped.md", ja = "measure_stopped.ja.md";
        assert.equal(cell, "[EN](" + en + "#" + tag + ") · [日本語](" + ja + "#" + tag + ")");
        for (const f of [en, ja]) assert.ok(read(f).includes('id="' + tag + '"'));
      }
      checked++;
    }
  }
  assert.equal(checked, 56);
  assert.match(index, /For SIGNAL, choose a plan/);
  assert.match(index, /Stopped AUTO and SIGNAL can be started in Logic Pro \(AU.*Bitwig Studio \(VST3\) and Pro Tools \(AAX, macOS 14\.2 or later\) on Mac, and Cubase, Studio Pro, REAPER and Sonar \(VST3\) and Pro Tools \(AAX\) on Windows\./);
  assert.match(index, /This is not proof of saving and opening a result in Kirin OS/);
  assert.match(index, /MacはLogic Pro（AU、macOS 14.2以降）.*Bitwig Studio（VST3）・Pro Tools（AAX、macOS 14.2以降）です。WindowsはCubase・Studio Pro・REAPER・Sonar（VST3）とPro Tools（AAX）です。/);
  assert.match(index, /WindowsはCubase[^\n]*Pro Tools（AAX）です。保存できたことやKirin OSで開けたことを示すものではありません/);
  assert.doesNotMatch(index, /is still being checked|は確認中です/);
  assert.doesNotMatch(index, /qualification is Logic Pro \(AU\) only/);
  assert.match(index, /not a compatibility certificate/);
  assert.doesNotMatch(index, /All Keep|Start Record|all hosts passed/i);
});

test("device-buffer confirmation is conditional, is not Start, and is not a host pass", () => {
  const d = read("host_feature_index.md").split("### Device setting and stopped processing")[1];
  assert.ok(d);
  assert.match(d, /setting and the actual stopped processing block are separate/);
  assert.match(d, /only if it appears/);
  assert.match(d, /does not start a measurement/);
  assert.match(d, /If the menu is absent or Start remains unavailable, keep playback stopped/);
  assert.match(d, /オーディオのバッファ設定と、停止中に実際に届いた処理サイズは別/);
  assert.match(d, /「AUTO・SIGNALのオーディオのバッファ」が表示された場合だけ/);
  assert.match(d, /選んでも測定は始まりません/);
  assert.match(d, /設定値は推定せず、以前の測定結果を今回の測定の根拠にしない/);
});
