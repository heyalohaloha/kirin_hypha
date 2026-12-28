import test from 'node:test';
import assert from 'node:assert/strict';
import vm from 'node:vm';
import fs from 'node:fs';
import { buildPkgDistribution } from './pkg_distribution_checks.mjs';
const config={version:'1.1.60',componentId:'com.kirinmastering.hypha.plugins',productId:'com.kirinmastering.hypha.installer',packageFile:'KirinHyphaPlugins.pkg',minimumKB:20480};
function setup({host='12.0',volume='12.0',available=20480,mountpoint='/',lang='en'}={}){
 const {script,strings}=buildPkgDistribution(config);
 const my={result:{},target:{systemVersion:volume,availableKilobytes:available,mountpoint}};
 const compareVersions=(a,b)=>{a=a.split('.').map(Number);b=b.split('.').map(Number);for(let i=0;i<Math.max(a.length,b.length);i++){const diff=(a[i]||0)-(b[i]||0);if(diff)return Math.sign(diff);}return 0;};
 const context=vm.createContext({my,system:{version:{ProductVersion:host},compareVersions,localizedString(key){const match=strings[lang].split('\n').find(l=>l.startsWith(JSON.stringify(key)));return JSON.parse(match.split(' = ')[1].slice(0,-1));}}});
 vm.runInContext(script,context);
 return {my,host:()=>vm.runInContext('installationCheck()',context),volume:()=>vm.runInContext('volumeCheck()',context)};
}
test('host and target version checks show fatal localized reason; exactly 12.0 passes',()=>{
 const a=setup({host:'11.7',lang:'ja'});assert.equal(a.host(),false);assert.equal(a.my.result.type,'Fatal');assert.match(a.my.result.message,/macOS 12以降/);
 const b=setup({volume:'11.7'});assert.equal(b.volume(),false);assert.match(b.my.result.message,/macOS 12 or later/);
 const c=setup();assert.equal(c.host(),true);assert.equal(c.volume(),true);
});
test('volume space and unavailable target are explicit and localized',()=>{
 const a=setup({available:20479});assert.equal(a.volume(),false);assert.match(a.my.result.message,/insufficient free space/);
 const b=setup({available:0,lang:'ja'});assert.equal(b.volume(),false);assert.match(b.my.result.message,/空き容量/);
 const c=setup({mountpoint:''});assert.equal(c.volume(),false);assert.match(c.my.result.message,/cannot determine/);
 const d=setup({available:NaN});assert.equal(d.volume(),false);
});
test('Distribution binds component, localization, supported architectures and prior signed builder flow',()=>{
 const p=buildPkgDistribution(config);assert.match(p.distribution,/<installation-check script="installationCheck\(\)"\/>/);
 assert.match(p.distribution,/<volume-check script="volumeCheck\(\)"\/>/);assert.match(p.distribution,/KirinHyphaPlugins\.pkg/);
 assert.match(p.distribution,/hostArchitectures="arm64,x86_64"/);assert.doesNotMatch(p.script,/system\.run/);
 assert.ok(p.strings.en.includes('hypha.os'));assert.ok(p.strings.ja.includes('hypha.os'));
 const builder=fs.readFileSync(new URL('./build_kirin_hypha_pkg.mjs',import.meta.url),'utf8');
 assert.match(builder,/buildPkgDistribution\(/);assert.match(builder,/'--distribution', distributionPath/);
 assert.match(builder,/'--resources', distributionResources/);assert.match(builder,/'--sign', identity, '--timestamp'/);
 assert.match(builder,/verifyPackagedPayload\(PACKAGE_PATH, releaseIdentity, stagedApp\)/);
 assert.throws(()=>buildPkgDistribution({...config,minimumKB:0}));
});
