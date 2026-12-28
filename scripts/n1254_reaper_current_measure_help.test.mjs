import assert from "node:assert/strict";
import fs from "node:fs";
import {test} from "node:test";
const read=p=>fs.readFileSync(new URL("../"+p,import.meta.url),"utf8");
test("fixed host manual does not present earlier or unverified results as current",()=>{
    const en=read("docs/manual/measure_stopped.md");
    const ja=read("docs/manual/measure_stopped.ja.md");
    assert.ok(en.includes("If the normal REAPER project has PRE and POST on different tracks, timing for one track is not proof for the other. Confirm the active PRE/POST pair and current routing; if timing stays unverified, a new stopped result has not been established. Keep the current status separate from SOUND playback or an older saved result."));
    assert.ok(ja.includes("PREとPOSTを別トラックに置いた場合、片方の時刻だけではもう片方の時刻は分かりません。現在のPREとPOST、音声経路を確認します。時刻が未確認のままなら、新しい停止中の測定は確認できていません。再生中のSOUNDや以前の保存結果とは分けます。"));
    assert.match(read("juce_shell/src/signal/HostBuffer.cpp"), /readStoppedDevice/);
    assert.match(read("juce_shell/src/signal/ProductLogicAutoPressController.h"), /expireAutoResultContext/);
    assert.match(read("juce_shell/src/PluginEditorFeedback.cpp"), /Not saved: the display changed. Save again./);
});
