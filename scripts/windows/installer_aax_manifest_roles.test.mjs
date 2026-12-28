import assert from "node:assert/strict";
import { test } from "node:test";
import { readFileSync } from "node:fs";
import { fileURLToPath } from "node:url";
import { hasInstallerAaxRolePair } from "./installer_aax_manifest_roles.mjs";

// These are metadata-only fixtures, not PACE, installer or release proof.
const i={commit:"fixtureA",bNumber:"fixtureB"};
const reference={manifest:{source:{commit:i.commit,b_number:i.bNumber}}};
const pre={role:"PRE"},post={role:"POST"};
test("VST3-only remains the zero-AAX path",()=>assert.equal(hasInstallerAaxRolePair([],null,i),false));
test("one PRE and one POST from the matching candidate",()=>assert.equal(hasInstallerAaxRolePair([pre,post],reference,i),true));
test("two copies of only one role do not constitute an AAX pair",()=>{
  for(const bad of [[pre],[post],[pre,pre],[post,post],[pre,post,{role:"EXTRA"}],[]])
    assert.throws(()=>hasInstallerAaxRolePair(bad,reference,i),/one PRE and one POST/);
});
test("missing or crossed candidate provenance is not a complete manifest",()=>{
  assert.throws(()=>hasInstallerAaxRolePair([post,pre],null,i),/same source/);
  assert.throws(()=>hasInstallerAaxRolePair([post,pre],reference,{...i,commit:"fixtureC"}),/same source/);
  assert.throws(()=>hasInstallerAaxRolePair([post,pre],reference,{...i,bNumber:"some-other-build"}),/same source/);
});
test("the installed-format declaration uses the checked pair, not a role count",()=>{
  const f=readFileSync(new URL("./build-installer.mjs",import.meta.url),"utf8");
  assert.match(f,/const aaxIncluded = hasInstallerAaxRolePair\(aaxPayloadRecords, aaxProvenance, opts\)/);
  assert.match(f,/formats: aaxIncluded \? \['VST3', 'AAX'\] : \['VST3'\]/);
  assert.match(f,/aax_included: aaxIncluded/);
  assert.match(f,/public_ready: false/);
});

test("build-installer.mjs keeps the shebang on line 1 and parses as a module", async () => {
  const url = new URL("./build-installer.mjs", import.meta.url);
  const first = readFileSync(url, "utf8").split("\n", 1)[0];
  assert.equal(first, "#!/usr/bin/env node");
  const { spawnSync } = await import("node:child_process");
  const r = spawnSync(process.execPath, ["--check", fileURLToPath(url)], { encoding: "utf8" });
  assert.equal(r.status, 0, r.stderr);
});
