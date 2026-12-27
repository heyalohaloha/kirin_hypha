import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
const read=f=>fs.readFileSync(new URL('../juce_shell/src/signal/'+f, import.meta.url),'utf8');
test('the opt-in POST admission TSV distinguishes the two Sonar executable labels without changing Start', () => {
 const log=read('ProductAdmissionDiag.cpp');
 assert.match(log,/const auto exe = juce::String::fromUTF8 \(id->host.executable\)\.toLowerCase\(\)/);
 assert.match(log,/sonarDiagnosticLabel \(id->host.wrapper, exe\.toRawUTF8\(\)\)/);
 assert.match(log,/if \(! enabled\(\)\) return/);
 assert.doesNotMatch(read('ProductControllerObserve.h'), /sonarDiagnosticLabel/);
});

import {readFileSync} from "node:fs";


test("fixed v236: SONAR-CAKEWALK normal routing evidence remains distinct", () => {
    { const x=readFileSync(new URL("../juce_shell/src/signal/ProductBlockMessage.h",import.meta.url),"utf8"); for (const s of ["executable.equalsIgnoreCase (\"Sonar\") || executable.equalsIgnoreCase (\"Cakewalk\")", "return wrapper == 2 && sonarExecutableLabel (executable);"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/signal/SonarDiagnosticLabel.h",import.meta.url),"utf8"); for (const s of ["cakewalk sonar.exe", "cakewalk.exe"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/measure/MeasureLayout.h",import.meta.url),"utf8"); for (const s of ["BLOCKED SONAR DEVICE BUFFER", "BLOCKED SONAR NO RECENT PROCESSING", "Always Stream Audio Through FX", "Audio > Driver Settings"]) assert.ok(x.includes(s), s); }
});
