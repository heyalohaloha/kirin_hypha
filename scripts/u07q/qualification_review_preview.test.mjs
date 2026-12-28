import assert from 'node:assert/strict';
import test from 'node:test';
import {prepareQualificationReviewPreview as preview, compareQualificationProofMetadata as compare} from './qualification_review_preview.mjs';

// These are stubs *of returned values*, not receipt/approval fixtures or files.
// Fake platform builds and version labels cannot claim a physical observation.
const candidate = 'b'.repeat(40);
const stub = (family, wrapper, platform = 'macOS', suffix = '1') => ({
    status: 'review-draft-only',
    approval: {commit: candidate},
    scope: {family, wrapper, osBuild: platform + ' FIXTURE-BUILD-' + suffix,
        processArchitecture: platform === 'macOS' ? 'fixture-arm64' : 'fixture-x64',
        executable: 'fixture internal executable', hostVersion: 'FIXTURE-' + suffix},
});
const wrap = {Au: 'AU', Vst3: 'VST3', Aax: 'AAX'};
const windowsRow = (family, wrapper, draft) =>
    ({family, wrapper: wrap[wrapper], status: 'review-draft-only', draft});
const winBatch = (rows, props = {}) =>
    ({schema: 'kirin-u07q-windows-review-v1', commit: candidate, qualification: false, rows, ...props});
const read = (macDrafts = [], windowsReview) => preview({candidate, macDrafts, windowsReview});
const mac = [
    ['REAPER', 'Reaper', 'Au'],
    ['REAPER', 'Reaper', 'Vst3'],
    ['Cubase', 'Cubase', 'Vst3'],
    ['Studio Pro', 'StudioPro', 'Au'],
    ['Studio Pro', 'StudioPro', 'Vst3'],
    ['Pro Tools', 'ProTools', 'Aax'],
];
const windows = [
    ['REAPER', 'Reaper', 'Vst3'],
    ['Cubase', 'Cubase', 'Vst3'],
    ['Sonar/Cakewalk', 'Cakewalk', 'Vst3'],
    ['Studio Pro', 'StudioPro', 'Vst3'],
    ['Pro Tools', 'ProTools', 'Aax'],
];

function assertPreview(result, tuples) {
    assert.equal(result.qualification, false);
    assert.equal(result.runtimeTableChanges, 0);
    assert.deepEqual(result.publishableRows, []);
    assert.equal(result.drafts.length, tuples.length);
    result.drafts.forEach((row, index) => {
        const [host, format, platform] = tuples[index];
        assert.equal(row.status, 'review-draft-only');
        assert.equal(row.runtimeTablePreview.writeAllowed, false);
        assert.deepEqual(row.runtimeTablePreview.scope, row.scope);
        assert.deepEqual([row.scope.host, row.scope.format, row.scope.platform], [host, format, platform]);
        assert.equal(row.releaseCopyReview.notForPublication, true);
        assert.match(row.manualReview.en, /^\[REVIEW DRAFT:/u);
        assert.match(row.manualReview.ja, /^［審査案/u);
        assert.match(row.releaseCopyReview.en, /^\[PRIVATE DRAFT:/u);
        assert.match(row.releaseCopyReview.ja, /^［非公開/u);
        for (const view of [row.manualReview, row.releaseCopyReview]) for (const value of Object.values(view)) {
            if (typeof value !== 'string') continue;
            for (const field of ['host', 'format', 'osBuild', 'architecture', 'hostVersion'])
                assert.ok(value.includes(row.scope[field]), field);
            assert.ok(!value.includes(row.runtimeTablePreview.executable));
        }
        assert.ok(!('approval' in row));
        assert.ok(!('rustSource' in row));
    });
}

test('all eleven pre-existing Mac/Windows output combinations reach three private previews', () => {
    const macDrafts = mac.map(([, family, wrapper]) => stub(family, wrapper));
    const rows = windows.map(([label, family, wrapper]) =>
        windowsRow(label, wrapper, stub(family, wrapper, 'Windows')));
    const result = read(macDrafts, winBatch(rows));
    assertPreview(result, [
        ...mac.map(([label,, wrapper]) => [label, wrap[wrapper], 'macOS']),
        ...windows.map(([label,, wrapper]) => [label, wrap[wrapper], 'Windows']),
    ]);
    assert.deepEqual(result.held, []);
});

test('six DAW stubs: Logic is a legacy reference, never a new U07Q projection', () => {
    const rows = windows.map(([label, family, wrapper]) =>
        windowsRow(label, wrapper, stub(family, wrapper, 'Windows')));
    // The current common reader has no new Logic draft. Even an impossible
    // return stub is not a way to renew the pre-existing Logic policy.
    const result = read([stub('LogicPro', 'Au')], winBatch(rows));
    assertPreview(result, windows.map(([label,, wrapper]) => [label, wrap[wrapper], 'Windows']));
    assert.deepEqual(result.held, [{source: 'mac-review', index: 0, reason: 'out-of-display-scope'}]);
});

test('receipt not delivered or not yet reviewed leaves no target text', () => {
    const result = read([{step: 'collect', qualification: 'not-reviewed'}], winBatch([
        {family: 'REAPER', wrapper: 'VST3', status: 'missing-supervisor-receipt'},
        {family: 'Cubase', wrapper: 'VST3', status: 'not-accepted', reason: 'private file path'},
    ]));
    assertPreview(result, []);
    assert.deepEqual(result.held.map(i => i.reason), ['no-review-draft', 'no-supervisor-receipt', 'no-review-draft']);
    assert.ok(!JSON.stringify(result).includes('private file path'));
});

test('a stale single result or stale batch never rolls forward; eligible sibling stays review-only', () => {
    const stale = stub('Reaper', 'Au');
    stale.approval.commit = 'a'.repeat(40);
    const result = read([stale, stub('Cubase', 'Vst3')], winBatch([], {commit: 'a'.repeat(40)}));
    assertPreview(result, [['Cubase', 'VST3', 'macOS']]);
    assert.deepEqual(result.held.map(i => i.reason), ['different-candidate', 'unmatched-review-batch']);
});

test('Windows cannot inherit Mac, wrong DAW, or wrong Pro Tools format', () => {
    const result = read([], winBatch([
        windowsRow('REAPER', 'Vst3', stub('Reaper', 'Vst3')),
        windowsRow('Studio Pro', 'Vst3', stub('Cubase', 'Vst3', 'Windows')),
        windowsRow('Pro Tools', 'Aax', stub('ProTools', 'Vst3', 'Windows')),
        windowsRow('Sonar/Cakewalk', 'Vst3', stub('Cakewalk', 'Vst3', 'Windows')),
    ]));
    assertPreview(result, [['Sonar/Cakewalk', 'VST3', 'Windows']]);
    assert.deepEqual(result.held.map(i => i.reason), ['out-of-display-scope', 'windows-row-mismatch', 'windows-row-mismatch']);
});

test('same presentation scope is ambiguous; exact OS/host version differences remain distinct', () => {
    const one = stub('Reaper', 'Au'), clone = stub('Reaper', 'Au'), another = stub('Reaper', 'Au', 'macOS', '2');
    clone.scope.executable += ' variant';
    const result = read([one, clone, another]);
    assertPreview(result, [['REAPER', 'AU', 'macOS']]);
    assert.equal(result.drafts[0].scope.hostVersion, 'FIXTURE-2');
    assert.deepEqual(result.held.map(i => i.reason), ['ambiguous-duplicate', 'ambiguous-duplicate']);
});

test('unexpected qualification flag, malformed display metadata and missing exact candidate fail separately', () => {
    const malformed = stub('StudioPro', 'Au');
    malformed.scope.hostVersion = ' ';
    const result = read([malformed], winBatch([], {qualification: true}));
    assertPreview(result, []);
    assert.deepEqual(result.held.map(i => i.reason), ['out-of-display-scope', 'unmatched-review-batch']);
    assert.throws(() => preview({candidate: 'unpinned'}), /fixed candidate/u);
});

test('a preview does not alter the reader result, and missing data on a second call is not cached', () => {
    const reviewed = stub('Reaper', 'Au');
    Object.freeze(reviewed.scope);
    Object.freeze(reviewed.approval);
    Object.freeze(reviewed);
    const result = read([reviewed]);
    assertPreview(result, [['REAPER', 'AU', 'macOS']]);
    result.drafts[0].runtimeTablePreview.scope.host = 'local display edit';
    assert.equal(result.drafts[0].scope.host, 'REAPER');
    assert.equal(reviewed.scope.family, 'Reaper');
    assertPreview(read(), []);
});


test('separately filed metadata is compared without making a runtime row or an approval', () => {
    const input = stub('Reaper', 'Vst3', 'Windows');
    input.approval.file = 'TEST ONLY fixture reference';
    input.approval.sha256 = 'a'.repeat(64);
    const filed = {...input.approval, scope:{...input.scope}};
    const view = compare(input, filed);
    assert.equal(view.status, 'metadata-matches-review-only');
    assert.equal(view.runtimeTableChanges, 0);
    assert.equal(view.writeAllowed, false);
    assert.ok(!('rustSource' in view));
    assert.ok(!JSON.stringify(view).includes(filed.sha256));
    assert.equal(compare(input, null).reason, 'missing-filed-reference');
    assert.equal(compare(input, {...filed, sha256:'b'.repeat(64)}).reason, 'filed-reference-differs');
    assert.equal(compare(input, {...filed, scope:{...filed.scope, wrapper:'Au'}}).reason, 'filed-reference-differs');
    assert.equal(compare(input, filed, [{...input.scope}]).reason, 'already-listed-review-scope');
    assert.equal(compare({...input, approval:{...input.approval, file:''}}, filed).reason, 'missing-proof-metadata');
    assert.equal(compare(input, {...filed, commit:'a'.repeat(40)}).reason, 'filed-reference-differs');
});
