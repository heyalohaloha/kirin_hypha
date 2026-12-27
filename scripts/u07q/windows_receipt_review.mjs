import {readFileSync} from 'node:fs';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import {proposal} from './qualification_proposal.mjs';

export const windowsScope = Object.freeze([
    ['REAPER', 'Reaper', 'VST3', 'Vst3'],
    ['Cubase', 'Cubase', 'VST3', 'Vst3'],
    ['Sonar/Cakewalk', 'Cakewalk', 'VST3', 'Vst3'],
    ['Studio Pro', 'StudioPro', 'VST3', 'Vst3'],
    ['Pro Tools', 'ProTools', 'AAX', 'Aax'],
].map(Object.freeze));
const hex = (s, n) => typeof s === 'string' && s.length === n && /^[a-f0-9]+$/.test(s);
const valid = (condition, reason) => { if (!condition) throw new Error(reason); };

// Explicit approval references only. The four-host VST3 Stage/Collect helper
// does not prepare Pro Tools; a separate evidence path is required for AAX.
// All outcomes are read-only draft reviews and never a deployment/approval.
export function reviewWindowsReceipts({root, expectedCommit, manifest}) {
    valid(hex(expectedCommit, 40)
        && manifest?.schema === 'kirin-u07q-windows-approval-input-v1'
        && manifest.commit === expectedCommit && Array.isArray(manifest.receipts)
        && manifest.receipts.length <= windowsScope.length, 'unpinned Windows manifest');
    const entries = new Map();
    const paths = new Set();
    for (const r of manifest.receipts) {
        valid(windowsScope.some(([family,,wrapper]) => r?.family === family && r.wrapper === wrapper),
            'unknown Windows host/wrapper');
        valid(!entries.has(r.family) && hex(r.judgmentSha,64)
            && typeof r.judgment === 'string' && !paths.has(r.judgment.toLowerCase()),
            'duplicate host/path or unpinned receipt digest');
        entries.set(r.family, r);
        paths.add(r.judgment.toLowerCase());
    }
    const rows=windowsScope.map(([family, familyKey, wrapper, wrapperKey])=>{
        const label={family, wrapper};
        const receipt=entries.get(family);
        if (!receipt) return {...label,status:'missing-supervisor-receipt'};
        try {
            const p=proposal({root,expectedCommit,judgment:receipt.judgment,judgmentSha:receipt.judgmentSha});
            valid(p.scope.osBuild.startsWith('Windows ') && p.scope.family===familyKey
                && p.scope.wrapper===wrapperKey, 'receipt does not match this Windows host/wrapper');
            return {...label,status:'review-draft-only',draft:p};
        } catch (error) {
            return {...label,status:'not-accepted',reason:error.message};
        }
    });
    return {schema:'kirin-u07q-windows-review-v1',commit:expectedCommit,qualification:false,rows};
}

if (process.argv[1] && path.resolve(process.argv[1])===fileURLToPath(import.meta.url)) {
    try {
        const [root,expectedCommit,manifestPath]=process.argv.slice(2);
        const raw=readFileSync(manifestPath);
        valid(raw.length<=32768,'manifest is too large');
        const result=reviewWindowsReceipts({root,expectedCommit,manifest:JSON.parse(raw.toString('utf8').replace(/^\uFEFF/,''))});
        process.stdout.write(JSON.stringify(result,null,2)+'\n');
        if (result.rows.some(row=>row.status!=='review-draft-only')) process.exitCode=2;
    } catch (error) {
        console.error('U07Q review input rejected:',error.message);
        process.exitCode=1;
    }
}
