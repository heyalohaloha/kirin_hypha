import assert from 'node:assert/strict';
import fs from 'node:fs';
import test from 'node:test';
const src = file => fs.readFileSync(new URL('../juce_shell/src/' + file, import.meta.url), 'utf8');
test('Windows reaper64 stem reaches the genuine device query and the stopped-audio explanation', () => {
 const identity=src('HostExecutableIdentity.cpp');
 assert.match(identity,/Identity identity \{ executable\.getFileNameWithoutExtension\(\)/);
 const controller=src('signal/ProductControllerObserve.h');
 assert.match(controller,/put \(h\.executable, separateAu \? juce::String \("Logic Pro"\) : productHost\.name\)/);
 const q=src('signal/HostBuffer.cpp').split('BufferEvidence readHostBuffer')[1];
 const message=src('signal/ProductBlockMessage.h');
 const alias=src('signal/ReaperStoppedHostAlias.h');
 assert.match(alias,/if \(! windows \|\| \(text.size\(\) != 8 && text.size\(\) != 12\)\) return false;\s*const std::string_view expected = text.size\(\) == 8 \? "reaper64" : "reaper64.exe";/);
 assert.match(alias,/bool reaperVst3HostLabel[\s\S]*return reaper64WindowsLabel \(text, windows\);/);
 assert.match(message,/bool reaperVst3DisplayName[^{]*\{\s*#if JUCE_WINDOWS\s*constexpr bool windows = true;\s*#else\s*constexpr bool windows = false;\s*#endif\s*return wrapper == 2 && reaperVst3HostLabel \(executable.toRawUTF8\(\), windows\);/);
 assert.match(q,/if \(reaperVst3DisplayName \(h.wrapper, name\)\)\s*\{\s*BufferEvidence evidence \{\};\s*if \(api\.readStoppedDevice/);
 assert.match(q,/if \(api.readStoppedDevice[\s\S]*?evidence.valid = evidence.observedAtNs && evidence.generation && evidence.deviceIdentity/);
 assert.match(message,/reaperVst3DisplayName \(wrapper, executable\)\)\s*return "BLOCKED REAPER NO RECENT PROCESSING";/);
});
