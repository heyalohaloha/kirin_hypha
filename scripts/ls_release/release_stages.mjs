// Required release stages and their direct prerequisites, in the default execution order.
export const STAGE_DEPENDENCIES = Object.freeze({
  'provenance-inputs': [], ci: ['provenance-inputs'], 'source-delivery': ['ci'],
  'macos-au-vst3': ['source-delivery'], 'macos-aax': ['macos-au-vst3'], windows: ['macos-aax'],
  // The PKG is built before host acceptance: one administrator install of that PKG serves the
  // host tests and the clean-install check, and every host test runs the bytes users receive.
  freeze: ['windows'], packages: ['freeze'], hosts: ['packages'], provenance: ['hosts'],
  distribution: ['provenance'], github: ['distribution'], hp: ['github'],
  postrelease: ['hp'], ls: ['distribution'],
});
export const STAGES = Object.keys(STAGE_DEPENDENCIES);
export const LS_NOT_REQUIRED_REASON = 'Lemon Squeezy not used (owner decision 2026-12-17)';
export function lsNotRequired(state) {
  return !state.inputs?.lsState && state.stages.ls?.status === 'NOT_REQUIRED'
    && state.stages.ls?.reason === LS_NOT_REQUIRED_REASON
    && state.stages.distribution?.status === 'PASS';
}
export function releaseComplete(state) {
  return STAGES.every(stage => state.stages[stage]?.status === 'PASS'
    || (stage === 'ls' && lsNotRequired(state)));
}
export function prerequisites(stage) {
  if (!Object.hasOwn(STAGE_DEPENDENCIES, stage)) throw new Error('Unknown release stage');
  const result = new Set();
  const add = name => { for (const dep of STAGE_DEPENDENCIES[name]) { add(dep); result.add(dep); } };
  add(stage); return STAGES.filter(name => result.has(name));
}
export function stagePlan(until) {
  const targets = { packages: ['packages'], hp: ['hp'], postrelease: ['postrelease'], ls: ['ls'], complete: ['postrelease', 'ls'] }[until];
  if (!targets) throw new Error('Invalid --until');
  const required = new Set();
  const add = stage => { for (const dep of STAGE_DEPENDENCIES[stage]) add(dep); required.add(stage); };
  targets.forEach(add);
  return STAGES.filter(stage => required.has(stage));
}

// Planning metadata only: no filesystem, credentials, network, or native runner.
// Input presence is never a claim that a file, permission or receipt is valid.
const STAGE_REQUIREMENTS = Object.freeze({
  'provenance-inputs': { inputs: ['windowsFactoryRepository', 'windowsFactoryCommit'], evidence: ['factory identity', 'embedded materials distribution rights'], operator: 'review-rights' },
  ci: { inputs: ['ciRun'], evidence: ['complete green same-commit CI receipt'], operator: 'select-existing-run' },
  'source-delivery': { inputs: ['provenanceReport'], optional: ['sourceArchive'], evidence: ['private provenance report', 'matching Corresponding Source archive', 'legal delivery'], operator: 'review-evidence' },
  'macos-au-vst3': { evidence: ['runtime/toolchain', 'clean candidate', 'Apple signing and notarization authorization'], operator: 'authorized-producer' },
  'macos-aax': { inputs: ['sdk','licenseConfirmed'], evidence: ['approved AAX SDK and signing producer', 'signed AAX receipt'], operator: 'confirm-license-and-producer' },
  windows: { inputs: ['windowsInstallerDir','windowsFactoryRepository','windowsFactoryCommit','windowsPromotionRun','windowsArtifactArchive'], evidence: ['approved signed-full delivery', 'promotion', 'exact source and CI binding'], operator: 'approved-factory' },
  freeze: { inputs: ['sdk'], optional: ['updatePublicKey'], evidence: ['verified payload bytes', 'criteria and toolchain receipt', 'input binding'], operator: 'none-additional' },
  packages: { evidence: ['frozen candidate', 'legal-delivery tree', 'package signing/notarization', 'retained staple receipt when resuming'], operator: 'authorized-producer' },
  hosts: { inputs: ['hostsReport'], evidence: ['A4 report bound to freeze', 'host tests on installed package bytes', 'safety rows'], operator: 'real-host-acceptance' },
  provenance: { inputs: ['provenanceReport'], evidence: ['exact-payload license, source and NOTICE evidence'], operator: 'review-evidence' },
  distribution: { inputs: ['distributionReport'], evidence: ['reverified package bytes', 'Apple verification', 'A5 distribution report'], operator: 'real-distribution-acceptance' },
  github: { inputs: ['hpRoot','notes','date'], evidence: ['immutable release inputs', 'authorized linked HP baseline', 'candidate and public-input approval'], owner: true, operator: 'public-write' },
  hp: { inputs: ['hpRoot','notes','date'], evidence: ['GitHub assets readback', 'approved HP preview and deployment receipts', 'candidate and public-input approval'], owner: true, operator: 'public-write' },
  postrelease: { inputs: ['postreleaseReport'], evidence: ['public downloads SHA', 'HP EN/JA readback', 'A7 report and installation/host proof'], operator: 'real-postrelease-acceptance' },
  ls: { inputs: ['lsState','lsReport'], evidence: ['legacy target state and readback only if selected'], owner: true, operator: 'legacy-optional' },
});
const bound = value => value ? 'bound-not-verified' : 'unbound';
export function describeStagePlan(state, options) {
  return stagePlan(options.until).map(stage => {
    const spec=STAGE_REQUIREMENTS[stage], inputs=state.inputs || {};
    const saved=state.stages?.[stage]?.status;
    const status=['PASS','FAIL','PENDING','RUNNING','NOT_REQUIRED'].includes(saved) ? saved : 'NOT_STARTED';
    const omitted=stage==='ls' && !inputs.lsState;
    const resume=state.releaseState==='RELEASE_INCIDENT' ? 'incident-reconciliation-required'
      : omitted ? (lsNotRequired(state) ? 'reverify-and-reuse' : 'record-not-required-after-distribution')
      : status==='PASS' ? 'reverify-and-reuse'
      : stage==='packages' && options.resumePkgStaple && ['FAIL','PENDING'].includes(status) ? 'explicit-staple-validation-required'
      : stage==='hosts' && status==='FAIL' && options.ownerDecision ? 'explicit-owner-decision-validation-required'
      : status==='RUNNING' || status==='FAIL' ? 'reconcile-retained-output'
      : status==='PENDING' ? 'resolve-checkpoint-and-reverify' : 'prerequisites-first';
    return {
      stage, prerequisites: [...STAGE_DEPENDENCIES[stage]], status, resume,
      channel: omitted ? 'not-required' : stage==='ls' ? 'legacy-opt-in' : 'required',
      inputBindings: Object.fromEntries((omitted ? [] : spec.inputs || []).map(name=>[name,bound(inputs[name])])),
      optionalBindings: Object.fromEntries((spec.optional || []).map(name=>[name,bound(inputs[name])])),
      evidence: omitted ? ['distribution PASS; no LS requests or upload'] : [...spec.evidence],
      operator: omitted ? 'none' : spec.operator,
      ownerApproval: !omitted && spec.owner ? 'required' : 'not-additional-public-approval',
      ...(spec.owner && !omitted ? { approvalBindings: {
        candidate: bound(options.publishApproved),
        ...(stage==='ls' ? {} : { publication: bound(options.publicationApproved) }),
      } } : {}),
    };
  });
}
