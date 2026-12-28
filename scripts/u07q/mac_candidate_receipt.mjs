/**
 * Private Mac U07Q handoff review. Only compares caller-supplied observations.
 * No host operations, filesystem access, signing, runtime start or qualification.
 */
export const sourceCommit = '958329dbdadd3a50cde1c83855c49d86c7c77f31';
const files = ['evidence.json', 'A.f32', 'B.f32', 'M.f32', 'callbacks.csv'];
const roles = ['pre', 'post', 'tap_a', 'tap_b'];
const hostFormats = new Map([
  ['REAPER', ['AU', 'VST3']], ['Cubase', ['VST3']],
  ['Studio Pro', ['AU', 'VST3']], ['Pro Tools', ['AAX']],
]);
const wrapper = { AU: 1, VST3: 2, AAX: 3 };
const clocks = { AU: 'AU render', VST3: 'VST3 continuous', AAX: 'AAX DAE' };
const digest = v => typeof v === 'string' && /^[a-f0-9]{64}$/.test(v);
const trialId = v => typeof v === 'string' && /^[a-f0-9]{32}$/.test(v);
const abs = v => typeof v === 'string' && v.startsWith('/') &&
  v.slice(1).split('/').every(part => part && part !== '.' && part !== '..' && !/[\x00-\x1f]/.test(part));
const range = (v, min, max) => Number.isSafeInteger(v) && v >= min && v <= max;
const recorded = v => typeof v === 'string' && v.trim() && v !== 'unknown';
const sameHashes = (a, b, fields) => fields.every(k => digest(a?.[k]) && a[k] === b?.[k]);

export function reviewMacCandidate(record = {}) {
  const fail = (step, reason) => ({ step, reason, qualification: 'not-reviewed' });
  const { plan, build, stage, collect } = record ?? {};
  if (plan?.commit !== sourceCommit || !hostFormats.get(plan?.host)?.includes(plan.format) ||
      !['arm64', 'x86_64'].includes(plan?.arch) || !abs(plan?.buildRoot))
    return fail('plan', 'wrong-candidate-or-route');
  if (!build) return fail('plan', 'specified-not-built');
  const { host, format, arch, buildRoot } = plan;
  if (build.commit !== sourceCommit || build.source !== 'clean source' || !digest(build.jucePatchReceiptSha256) ||
      build.u07q !== true || build.appRefTrial !== false || build.aaxDistribution !== false ||
      build.host !== host || build.format !== format || build.arch !== arch || build.buildRoot !== buildRoot ||
      !['clock', 'taps', 'bridge'].every(k => build.tests?.[k] === 0) ||
      !digest(build.preTree) || !digest(build.postTree) || !digest(build.bridgeSha256) ||
      build.bridgePath !== buildRoot + '/u07q-host/libKirinU07QBridge.dylib')
    return fail('build', 'receipt-incomplete-or-mismatched');
  if (format === 'AAX' && (!digest(build.aaxSdkApprovalReceiptSha256) || !digest(build.aaxLocalSigningReceiptSha256)))
    return fail('build', 'operator-aax-receipt-missing');
  if (!stage) return fail('build', 'receipt-matched-not-staged');
  if (stage.host !== host || stage.format !== format || stage.arch !== arch || !trialId(stage.trial) ||
      !sameHashes(build, stage, ['preTree', 'postTree', 'bridgeSha256']) || stage.bridgePath !== build.bridgePath)
    return fail('stage', 'wrong-or-altered-private-artifact');
  if (!collect) return fail('stage', 'receipt-matched-not-collected');
  const { evidence: e, originalHashes, copiedHashes } = collect;
  if (e?.commit !== sourceCommit || e.source !== 'clean source' || e.trial !== stage.trial ||
      !range(e?.run, 1, Number.MAX_SAFE_INTEGER) || !range(e?.plan, 1, Number.MAX_SAFE_INTEGER) ||
      !range(e?.process, 1, 0xffffffff))
    return fail('collect', 'mixed-candidate-or-trial-preserve-original');
  if (e.interrupted !== false || !['take captured', 'series captured, review required'].includes(e.status))
    return fail('collect', 'interrupted-or-incomplete-preserve-original');
  if (e.clock !== clocks[format] || !(roles.every(k => e[k]?.wrapper === wrapper[format] && e[k].architecture === arch &&
      recorded(e[k].executable) && e[k].executable === e.post?.executable &&
      recorded(e[k].host_version) && e[k].host_version === e.post?.host_version &&
      recorded(e[k].os_build) && e[k].os_build === e.post?.os_build &&
      e[k].rate_hz === e.post?.rate_hz && range(e[k].rate_hz, 8000, 384000) &&
      e[k].buffer_frames === e.post?.buffer_frames && range(e[k].buffer_frames, 1, 4096) &&
      e[k].frames === e.post?.frames && range(e[k].frames, 1, 4096) &&
      e[k].channels === e.post?.channels && [1, 2].includes(e[k].channels) &&
      e[k].precision === e.post?.precision && [32, 64].includes(e[k].precision))))
    return fail('collect', 'unbound-host-or-actual-shape-preserve-original');
  if (!sameHashes(originalHashes, copiedHashes, files) ||
      !files.slice(1).every(k => e[k + '_sha256'] === originalHashes[k]))
    return fail('collect', 'missing-or-mismatched-sha-preserve-original');
  return fail('collect', 'receipts-consistent-awaiting-human-evidence-review');
}
