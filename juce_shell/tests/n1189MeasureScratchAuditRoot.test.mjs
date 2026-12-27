import test from "node:test";
import assert from "node:assert/strict";
import {readFileSync} from "node:fs";
const f=(p)=>readFileSync(new URL("../"+p,import.meta.url),"utf8");
test("measure file scratch is an owned child in the active audit directory",()=>{
 const test=f("tests/measure_file_worker_contract_test.cpp");
 const setup=f("cmake/NativePathBudget.cmake");
 assert.match(setup,/KIRIN_HYPHA_PATH_BUDGET_ROOT=\$\{kirin_path_root\}/);
 assert.match(test,/getEnvironmentVariable \("KIRIN_HYPHA_PATH_BUDGET_ROOT", \{\}\)/);
 assert.match(test,/auditRoot.isEmpty\(\) \? juce::File::getCurrentWorkingDirectory\(\) : juce::File \(auditRoot\)/);
 assert.match(test,/require \(auditRoot.isEmpty\(\) \|\| parent == juce::File \(auditRoot\)\);[\s\S]*?parent.getChildFile \("measure-save-/);
 assert.match(test,/removeFixtureDirectory \(owned\)/);
});
test("path-budget protection hasn't changed or been excluded",()=>{
 const guard=f("tests/TestPathBudget.h");
 assert.match(guard,/recordPathsBeforeRemoval \(directory\);\s*return directory.deleteRecursively/);
 assert.match(f("cmake/NativePathBudget.cmake"),/APPEND PROPERTY FIXTURES_REQUIRED kirin_path_budget/);
});
