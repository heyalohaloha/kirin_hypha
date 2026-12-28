import assert from "node:assert/strict";
import fs from "node:fs";
import {test} from "node:test";
const read=p=>fs.readFileSync(new URL("../"+p,import.meta.url),"utf8");
test("fixed host manual does not present earlier or unverified results as current",()=>{
    const en=read("docs/manual/measure_stopped.md");
    const ja=read("docs/manual/measure_stopped.ja.md");
    assert.ok(en.includes("A prompt to confirm signal level is a step, not a completed AUTO result. If AUTO goes back to waiting, read the new reason. After changing the PRE/POST pair, changing audio format or reopening the project, confirm that the result belongs to the active pair before choosing Save. A result from the previous pair is not a new measurement."));
    assert.ok(ja.includes("信号の音量を確認する表示は途中の確認で、AUTOの完了ではありません。待機に戻ったら、いま表示されている理由を確認します。PREとPOSTの組を替えた、音声の形式を変えた、プロジェクトを開き直した場合は、現在の組の結果であることを確かめてから保存します。以前の組の結果は新しい測定ではありません。"));
    assert.match(read("juce_shell/src/signal/HostBuffer.cpp"), /readStoppedDevice/);
    assert.match(read("juce_shell/src/signal/ProductLogicAutoPressController.h"), /expireAutoResultContext/);
    assert.match(read("juce_shell/src/PluginEditorFeedback.cpp"), /Not saved: the display changed. Save again./);
});
