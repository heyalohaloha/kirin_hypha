import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
const root=new URL('../juce_shell/src/app_compare/', import.meta.url);
const s=fs.readFileSync(new URL('PostAppWinDirectJournal.cpp.inc',root),'utf8');
const w=fs.readFileSync(new URL('PostAppWinDirectWorker.cpp.inc',root),'utf8');
const ret=s.slice(s.indexOf('inline Settled settleGone'),s.indexOf('inline void settle (Journal'));
const rec=s.slice(s.indexOf('inline void settle (Journal'),s.indexOf('inline void recover'));
test('exact pass collects all row identities before any broader scan',()=>{
 assert.match(rec,/for \(const auto& row : pending\) exact.emplace_back \(row.key, row.leaf\)/);
 assert.match(rec,/present.size\(\) > 1[\s\S]*gone.push_back \(row\)[\s\S]*restore \(row, present.begin\(\)->second, nullptr\)/);
 assert.match(ret,/known.first == item.first && known.second.same \(target.leaf\)/);
});
test('each record is decided on its own; another of the same app is never removed with it (audit 17)',()=>{
 assert.match(s,/a.key.first == b.key.first[\s\S]*sameApplication \(a.key.second/);
 assert.match(rec,/for \(const auto& row : gone\)[\s\S]*settleGone \(row, only, exact, restored\) == Settled::keep\) journal.owe \(row\)/);
 assert.match(rec,/sameRecordedApp \(left, done\)\) left.hold = true/);
});
test('only a single lowered later process is raised, to its own recorded level (audit 16)',()=>{
 assert.match(ret,/startedLater \(target.leaf, line \(row\)\)\) continue;\s*if \(win_direct::nearReduced \(current.level\)\) lowered.push_back/);
 assert.match(ret,/Fresh::byHand\) \{ ambiguous.store \(true\); return Settled::keep; \}/);
 assert.match(ret,/SetMasterVolume \(row.before.level, nullptr\)/);
});
test('last reread and user movement are not overwritten',()=>{
 assert.match(ret,/last possible read before Set\./);
 assert.match(ret,/! target.matches \(item.first, false\) \|\| ! target.read \(current\)\) return Settled::keep;[\s\S]*nearReduced \(current.level\)\) return Settled::keep;[\s\S]*SetMasterVolume/);
 assert.doesNotMatch(ret,/SetMute/);
});
test('active prepare preserves exact and otherwise min known owing value',()=>{
 assert.match(s,/owedFor \(const Key& key, Process leaf\)/);
 assert.match(s,/row.key == key && row.leaf.same \(leaf\)/);
 assert.match(s,/row.before.level < lowest->before.level/);
 assert.match(w,/journal.owedFor \(key, target.leaf\)/);
});
test('no unrestored record is dropped; the last record is kept beside the new one (audit 18, 19)',()=>{
 assert.match(s,/! win_direct::recordsFit \(active.size\(\), left.size\(\)\)\) \{ full = true; return false; \}/);
 assert.doesNotMatch(s,/left.erase \(left.begin\(\)/);
 assert.match(s,/file.copyFileTo \(previous\(\)\)[\s\S]*MoveFileExW/);
 assert.match(s,/MoveFileExW[\s\S]*expected = text;\s*owed = std::move \(left\)/);
});
test('new active same-app row cannot silently replace another unsettled key',()=>{
 const write=s.slice(s.indexOf('bool write (const Records& active)'),s.indexOf('inline bool restore'));
 assert.match(write,/return live.key == row.key; \/\/ the on-disk key is unique/);
 assert.doesNotMatch(write,/sameApplication/);
});
