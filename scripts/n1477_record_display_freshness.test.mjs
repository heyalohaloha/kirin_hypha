import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import test from "node:test";

const source = readFileSync(new URL("../juce_shell/src/PluginEditorMeter.cpp", import.meta.url), "utf8");
const record = source.slice(source.indexOf("::refreshRecordPhase()"), source.indexOf("::updatePre()"));
const failedPoll = "if (! fresh || ! hypha::live_compare::Authority::sameSettledTicket";
test("an unavailable or changed-pair poll suspends cached comparison but keeps absolute values", () => {
  assert.match(record, /const bool fresh = processorRef\.pollRecordDisplay \(observed\);/);
  assert.match(record, /if \(fresh\)[\s\S]*cachedRecordDisplay = observed;/);
  assert.ok(record.includes(failedPoll));
  assert.ok(record.indexOf(failedPoll) < record.indexOf("observatoryView.setRecordDisplay"));
  assert.match(record, /auto visible = cachedRecordDisplay;/);
  assert.match(record, /visible\.pair_matches_current = 0;/);
  assert.match(record, /setRecordDisplay \(\s*visible,/);
  assert.doesNotMatch(record, /cachedRecordDisplay\.pair_matches_current =/);
});
