import assert from 'node:assert/strict';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import test from 'node:test';
import { readBudgetPolicy } from './hypha_release_contract.mjs';

// The publication stages stop unless the shared policy is readable, so its place is checked before a release.
function places(t) {
  const base = fs.mkdtempSync(path.join(os.tmpdir(), 'hypha-budget-test-'));
  const home = process.env.HOME;
  t.after(() => { process.env.HOME = home; fs.rmSync(base, { recursive: true, force: true }); });
  const root = path.join(base, 'root');
  fs.mkdirSync(root);
  fs.mkdirSync(path.join(base, 'home', '.codex'), { recursive: true });
  process.env.HOME = path.join(base, 'home');
  return { base, root, common: path.join(base, 'home', '.codex', 'AGENTS.md') };
}

test('the policy is read from the shared instructions or from the document they link to', t => {
  const { base, root, common } = places(t);
  fs.writeFileSync(common, '## GitHub予算\n');
  assert.doesNotThrow(() => readBudgetPolicy(root));
  const linked = path.join(base, 'Workflow.md');
  fs.writeFileSync(linked, '- eSignerとGitHubは別予算。\n');
  fs.writeFileSync(common, `See [the shared workflow](${linked}).\n`);
  assert.doesNotThrow(() => readBudgetPolicy(root));
});

test('a missing policy still stops the publication', t => {
  const { base, root, common } = places(t);
  assert.throws(() => readBudgetPolicy(root), /budget policy is unavailable/);
  const linked = path.join(base, 'Workflow.md');
  fs.writeFileSync(linked, '- 別の決まり\n');
  fs.writeFileSync(common, `See [the shared workflow](${linked}) and [a lost one](${base}/none.md).\n`);
  assert.throws(() => readBudgetPolicy(root), /budget policy is unavailable/);
});
