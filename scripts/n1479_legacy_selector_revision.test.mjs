import { readFileSync } from "node:fs";
import assert from "node:assert/strict";
import test from "node:test";
const legacy = readFileSync(new URL("../crates/hypha_post/src/lib.rs", import.meta.url), "utf8");
const editor = readFileSync(new URL("../crates/hypha_post/src/editor.rs", import.meta.url), "utf8");
test("legacy local presentation revisions are no longer constant", () => {
  assert.match(legacy, /legacy_pair_revision: Arc::clone\(&self\.params\.pair\.revision\)/);
  assert.match(legacy, /generation_fn\(&self\.params\.pair\.revision, &self\.params\)/);
  assert.doesNotMatch(legacy, /PairBindingGenerationFn = Arc::new\(\|\| 0\)/);
  assert.match(editor, /legacy_pair_revision::same_exact\(/);
  const internal = readFileSync(new URL("../crates/hypha_post/src/legacy_pair_revision.rs", import.meta.url), "utf8");
  assert.match(internal, /a\.project_dir == b\.project_dir/);
  assert.match(internal, /revision: Arc<LegacyPairRevision>/);
  assert.match(internal, /revision\.value\.store\(next, Ordering::Release\)/);
  assert.match(editor, /write_pair_claimed_at\(&state\.pair_claimed_at, claimed_at\);\s*super::legacy_pair_revision::advance_to\(&state\.legacy_pair_revision, &name, claimed_at\);\s*drop\(name\)/);
  assert.match(internal, /h\.selection == selection\s*&& h\.restore == restore/);
  assert.match(internal, /!revision\.restore_pending\(\)\s*&& revision\.committed/);
  assert.match(internal, /if revision\.restore_pending\(\)\s*\|\| revision\.committed\(\)/);
});

test("persistent fields clear poison before relinquishing the writer", () => {
  const source = readFileSync(new URL("../vendor/nih-plug-presentation/src/params/persist.rs", import.meta.url), "utf8");
  const start = source.indexOf("PersistentField<'a, T> for std::sync::RwLock<T>");
  assert.ok(start >= 0);
  const setter = source.slice(start, source.indexOf("fn map", start));
  assert.match(setter, /let mut guard = self\s*\.write\(\)[^;]+;\s*\*guard = new_value;\s*self\.clear_poison\(\);/);
});
