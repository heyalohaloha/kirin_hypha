// Internal review projection only. Input is an in-memory result of the existing
// reader, never a receipt file. This module has no I/O, approval, or apply API.
const hostNames = new Map([
    ['Reaper', 'REAPER'], ['Cubase', 'Cubase'], ['StudioPro', 'Studio Pro'],
    ['ProTools', 'Pro Tools'], ['Cakewalk', 'Sonar/Cakewalk'],
]);
const wrapperNames = new Map([['Au', 'AU'], ['Vst3', 'VST3'], ['Aax', 'AAX']]);
const recorded = (value) => typeof value === 'string' && value.length > 0
    && value === value.trim() && !/[\u0000-\u001f\u007f]/u.test(value);

function scopeOf(draft, platform, candidate) {
    if (draft?.status !== 'review-draft-only') return ['no-review-draft'];
    if (draft.approval?.commit !== candidate) return ['different-candidate'];
    const {family, wrapper, osBuild, processArchitecture, executable, hostVersion} = draft.scope ?? {};
    const host = hostNames.get(family), format = wrapperNames.get(wrapper);
    // Display labels only. The existing reader remains the authority for the
    // supported combinations; this cannot make a new combination admissible.
    if (!host || !format || ![osBuild, processArchitecture, executable, hostVersion].every(recorded)
        || !osBuild.startsWith(platform + ' ') || osBuild.length <= platform.length + 1
        || (platform === 'Windows' && format === 'AU')) return ['out-of-display-scope'];
    return [null, {host, format, platform, osBuild, architecture: processArchitecture, hostVersion}, executable];
}

function render(scope, executable) {
    const {host, format, osBuild, architecture, hostVersion} = scope;
    const en = host + ' ' + hostVersion + ' / ' + format + ', ' + osBuild + ' (' + architecture + ')';
    const ja = host + ' ' + hostVersion + ' / ' + format + '、' + osBuild + '（' + architecture + '）';
    return {
        status: 'review-draft-only',
        scope,
        runtimeTablePreview: {writeAllowed: false, scope: {...scope}, executable},
        manualReview: {
            ja: '［審査案・正式表の変更なし］' + ja,
            en: '[REVIEW DRAFT: OFFICIAL LIST UNCHANGED] ' + en,
        },
        releaseCopyReview: {
            notForPublication: true,
            ja: '［非公開・実機と配布版の照合は未確認］' + ja
                + '。停止中AUTO・SIGNALの提供範囲はこの案では確定しません。',
            en: '[PRIVATE DRAFT: DEVICE AND DISTRIBUTION NOT VERIFIED HERE] ' + en
                + '. This draft does not confirm availability of stopped AUTO or SIGNAL.',
        },
    };
}

export function prepareQualificationReviewPreview({candidate, macDrafts = [], windowsReview} = {}) {
    if (typeof candidate !== 'string' || !/^[a-f0-9]{40}$/u.test(candidate))
        throw new TypeError('A fixed candidate is required for the preview');
    const held = [], staged = new Map();
    const hold = (source, index, reason, scope = undefined) =>
        held.push(scope ? {source, index, reason, scope} : {source, index, reason});
    const take = (draft, platform, source, index, slot) => {
        const [failure, scope, executable] = scopeOf(draft, platform, candidate);
        if (failure) return hold(source, index, failure);
        if (slot && (scope.host !== slot.family || scope.format !== slot.wrapper))
            return hold(source, index, 'windows-row-mismatch');
        // One display entry, not one per receipt. Ambiguous duplicates stay
        // visible as a hold; don't favor the first source or the last writer.
        const key = JSON.stringify(Object.values(scope));
        const group = staged.get(key) ?? [];
        group.push({source, index, scope, executable});
        staged.set(key, group);
    };
    if (!Array.isArray(macDrafts)) throw new TypeError('Mac review results must be an array');
    macDrafts.forEach((draft, index) => take(draft, 'macOS', 'mac-review', index));
    if (windowsReview !== undefined) {
        if (windowsReview?.schema !== 'kirin-u07q-windows-review-v1'
            || windowsReview.qualification !== false || windowsReview.commit !== candidate
            || !Array.isArray(windowsReview.rows)) hold('windows-review', null, 'unmatched-review-batch');
        else windowsReview.rows.forEach((row, index) => {
            if (row?.status !== 'review-draft-only')
                return hold('windows-review', index, row?.status === 'missing-supervisor-receipt'
                    ? 'no-supervisor-receipt' : 'no-review-draft');
            take(row.draft, 'Windows', 'windows-review', index, row);
        });
    }
    const drafts = [];
    for (const group of staged.values()) {
        if (group.length > 1) for (const item of group)
            hold(item.source, item.index, 'ambiguous-duplicate', item.scope);
        else drafts.push(render(group[0].scope, group[0].executable));
    }
    return {
        schema: 'kirin-u07q-private-review-preview-v1', candidate, qualification: false,
        runtimeTableChanges: 0, publishableRows: [], drafts, held,
    };
}

// A separate comparison to aid the responsible reviewer. Values come from
// the existing verified reader and that reviewer's independent filed record,
// never from file discovery here. A match is metadata only, not an approval.
export function compareQualificationProofMetadata(review, filed, existingScopes = []) {
    const hold = reason => ({status: 'hold', reason, runtimeTableChanges: 0, writeAllowed: false});
    if (review?.status !== 'review-draft-only') return hold('no-review-draft');
    const {approval = {}, scope = {}} = review;
    const keys = ['family', 'wrapper', 'osBuild', 'processArchitecture', 'executable', 'hostVersion'];
    const recordedScope = entry => keys.every(key => recorded(entry?.[key]));
    const sha = text => typeof text === 'string' && /^[a-f0-9]{64}$/u.test(text);
    if (!recordedScope(scope) || !recorded(approval.file) || !sha(approval.sha256)
        || !Array.isArray(existingScopes) || existingScopes.some(row => !recordedScope(row)))
        return hold('missing-proof-metadata');
    if (!filed || !recorded(filed.file) || !sha(filed.sha256) || !recorded(filed.commit)
        || !recordedScope(filed.scope)) return hold('missing-filed-reference');
    if (filed.commit !== approval.commit || filed.file !== approval.file
        || filed.sha256 !== approval.sha256 || !keys.every(key => filed.scope[key] === scope[key]))
        return hold('filed-reference-differs');
    if (existingScopes.some(row => keys.every(key => row[key] === scope[key])))
        return hold('already-listed-review-scope');
    return {
        status: 'metadata-matches-review-only', writeAllowed: false, runtimeTableChanges: 0,
        checkWithSupervisor: ['family', 'wrapper', 'exact_scope', 'platform', 'u07_evidence', 'u07_sha256'],
        testExpectations: 'No changes until the actual filed decision and exact scope are approved.',
    };
}
