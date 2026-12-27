import assert from 'node:assert/strict';
import fs from 'node:fs';
import test from 'node:test';
const src = fs.readFileSync(new URL('../juce_shell/src/signal/HostBuffer.cpp', import.meta.url),'utf8');
test('Windows Studio unverified reason uses canonical whole-name gate but never returns a device buffer',()=>{
 const b=src.slice(src.indexOf('bool isWindowsVst3WithoutDeviceBufferReadback'),src.indexOf('bool isWindowsProToolsAax'));
 assert.match(b,/#if JUCE_WINDOWS[\s\S]*host.wrapper != 2[\s\S]*! complete \(host.executable\)/);
 assert.match(b,/studioDeviceBufferNotice \(host.wrapper, host.executable\)/);
 assert.doesNotMatch(b,/readHostBuffer|BufferEvidence|startsWith/);
});

import {readFileSync} from "node:fs";


test("fixed v236: STUDIO-PRO normal routing evidence remains distinct", () => {
    { const x=readFileSync(new URL("../juce_shell/src/PluginProcessor.cpp",import.meta.url),"utf8"); for (const s of ["heartbeatLive() const", "processBlockBypassed (juce::AudioBuffer<float>"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/PluginProcessorHostClock.cpp",import.meta.url),"utf8"); for (const s of ["hostProcessHeartbeat.fetch_add (1u, std::memory_order_release)"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/PluginProcessorService.cpp",import.meta.url),"utf8"); for (const s of ["const bool live = heartbeatLive()"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/signal/ProductBlockMessage.h",import.meta.url),"utf8"); for (const s of ["equalsIgnoreCase (\"Studio One\")", "equalsIgnoreCase (\"Studio Pro\")"]) assert.ok(x.includes(s), s); }
});
