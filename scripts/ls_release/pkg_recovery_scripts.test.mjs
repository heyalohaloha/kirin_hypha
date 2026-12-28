import assert from 'node:assert/strict';
import fs from 'node:fs';import os from 'node:os';import path from 'node:path';import test from 'node:test';import {spawnSync} from 'node:child_process';
import {buildInstallerRecoveryScripts} from './pkg_recovery_scripts.mjs';
const pre='Library/Audio/Plug-Ins/Components/Kirin Hypha PRE.component',post='Library/Audio/Plug-Ins/Components/Kirin Hypha POST.component';
const paths=[pre,post], version='1.1.60';
function fixture(t,selected=paths,mockDisk=false){
 const temp=fs.mkdtempSync(path.join(os.tmpdir(),'hypha-pkg-recovery-'));t.after(()=>fs.rmSync(temp,{recursive:true,force:true}));
 const root=fs.realpathSync(path.join(temp));const scripts=buildInstallerRecoveryScripts({version,teamId:'7N8BSMA684',signed:false,systemPaths:selected,requiredPaths:selected});
 const files={};for(const [name,s] of Object.entries(scripts)){const p=path.join(root,name+'.sh');let generated=s;
  if(mockDisk){
   const shim=path.join(root,'stat-fixture.sh');fs.writeFileSync(shim,`#!/bin/sh
if [ "$1" = -f ] && [ "$2" = %d ]; then
 case "$3" in "${root}/external-root"|"${root}/external-root/"*) [ -e "$3" ] || exit 1; echo 98765; exit 0;; esac
fi
exec /usr/bin/stat "$@"
`,{mode:0o700});generated=generated.replaceAll('/usr/bin/stat',shim);
  }
  fs.writeFileSync(p,generated);files[name]=p;}
 const run=(name)=>spawnSync('/bin/sh',[files[name],'','',''+root],{encoding:'utf8'});
 const bundle=(rel,v)=>{const p=path.join(root,rel,'Contents');fs.mkdirSync(p,{recursive:true});fs.writeFileSync(path.join(p,'Info.plist'),`<?xml version="1.0"?><plist version="1.0"><dict><key>CFBundleVersion</key><string>${v}</string><key>CFBundleShortVersionString</key><string>${v}</string></dict></plist>`);fs.writeFileSync(path.join(p,'marker'),v);};
 const marker=rel=>fs.readFileSync(path.join(root,rel,'Contents','marker'),'utf8');
 const base=path.join(root,'Library/Application Support/Kirin Hypha/installer-previous');
 const active=()=>fs.existsSync(base)?fs.readdirSync(base).filter(n=>n.startsWith('active-')):[];
 return {root,run,bundle,marker,base,active};
}
const ok=r=>assert.equal(r.status,0,r.stderr);
test('successful same-version or upgrade validates all new bundles and retires backup',t=>{
 const f=fixture(t);for(const p of paths)f.bundle(p,'1.1.59');ok(f.run('preinstall'));assert.equal(f.active().length,1);
 for(const p of paths)f.bundle(p,version);ok(f.run('postinstall'));assert.equal(f.active().length,0);
 assert.equal(f.marker(pre),version);ok(f.run('preinstall'));for(const p of paths)f.bundle(p,version);ok(f.run('postinstall'));
});
test('interrupted after backup, next preinstall restores then makes fresh backup',t=>{
 const f=fixture(t);for(const p of paths)f.bundle(p,'1.1.59');ok(f.run('preinstall'));ok(f.run('preinstall'));
 const a=f.active();assert.equal(a.length,1);assert.equal(fs.readFileSync(path.join(f.base,a[0],'previous',pre,'Contents/marker'),'utf8'),'1.1.59');
});
test('partial installation validation fails and restores previous files, preserves partial',t=>{
 const f=fixture(t);for(const p of paths)f.bundle(p,'1.1.59');ok(f.run('preinstall'));f.bundle(pre,version);
 assert.notEqual(f.run('postinstall').status,0);assert.equal(f.marker(pre),'1.1.59');assert.equal(f.marker(post),'1.1.59');
 const a=fs.readdirSync(f.base).find(n=>n.startsWith('recovered-'));assert.equal(fs.readFileSync(path.join(f.base,a,'interrupted',pre,'Contents/marker'),'utf8'),version);
});
test('mismatched new version is not silently accepted',t=>{
 const f=fixture(t);for(const p of paths)f.bundle(p,'1.1.59');ok(f.run('preinstall'));f.bundle(pre,version);f.bundle(post,'1.1.58');
 assert.notEqual(f.run('postinstall').status,0);assert.equal(f.marker(post),'1.1.59');
});
test('multiple active transactions refused before touching user data',t=>{
 const f=fixture(t);f.bundle(pre,'1.1.59');for(const n of ['active-one','active-two'])fs.mkdirSync(path.join(f.base,n),{recursive:true});
 assert.notEqual(f.run('preinstall').status,0);assert.equal(f.marker(pre),'1.1.59');
});
test('old user Library bundle is backed up, user project stays untouched',t=>{
 const f=fixture(t);const user='Users/qa/'+pre;f.bundle(user,'1.1.50');
 const userFile=path.join(f.root,'Users/qa/project.txt');fs.writeFileSync(userFile,'keep');
 ok(f.run('preinstall'));assert.equal(fs.existsSync(path.join(f.root,user)),false);
 assert.equal(fs.readFileSync(userFile,'utf8'),'keep');assert.notEqual(f.run('postinstall').status,0);assert.equal(f.marker(user),'1.1.50');
});
test('failed system backup restores any moved bundle, without modifying referent',t=>{
 const f=fixture(t);f.bundle(pre,'1.1.59');const link=path.join(f.root,post);fs.symlinkSync(path.join(f.root,pre),link);
 assert.notEqual(f.run('preinstall').status,0);
 assert.equal(f.marker(pre),'1.1.59');assert.equal(f.active().length,0);
 assert.equal(fs.readlinkSync(link),path.join(f.root,pre));
});
for(const bad of ['a-first','n-middle','z-last']) test('failure in '+bad+' rolls back all moved bundles',t=>{
 const f=fixture(t);
 for(const p of paths)f.bundle(p,'1.1.59');
 for(const home of ['a-first','n-middle','z-last'])f.bundle('Users/'+home+'/'+pre,'1.1.58');
 const pathToBad=path.join(f.root,'Users',bad,post);
 fs.symlinkSync(path.join(f.root,pre),pathToBad);
 const result=f.run('preinstall');
 assert.notEqual(result.status,0);
 for(const p of paths)assert.equal(f.marker(p),'1.1.59');
 for(const home of ['a-first','n-middle','z-last'])assert.equal(f.marker('Users/'+home+'/'+pre),'1.1.58');
 assert.equal(fs.readlinkSync(pathToBad),path.join(f.root,pre));assert.equal(f.active().length,0);
});
test('unsupported home names are reported and not touched while system finishes',t=>{
 const f=fixture(t);for(const p of paths)f.bundle(p,'1.1.59');
 for(const home of ['Space Home','利用者','Other+Name'])f.bundle('Users/'+home+'/'+pre,'1.1.58');
 const r=f.run('preinstall');ok(r);
 for(const p of paths)f.bundle(p,version);ok(f.run('postinstall'));
 for(const home of ['Space Home','利用者','Other+Name']){
  assert.equal(f.marker('Users/'+home+'/'+pre),'1.1.58');assert.ok(r.stderr.includes(home));
 }
 assert.equal(f.active().length,0);
});
test('unknown package path and invalid team identity rejected by generator',()=>{
 assert.throws(()=>buildInstallerRecoveryScripts({version,teamId:'7N8BSMA684',signed:true,systemPaths:['Users/private'],requiredPaths:['Users/private']}));
 assert.throws(()=>buildInstallerRecoveryScripts({version,teamId:'bad',signed:true,systemPaths:paths,requiredPaths:paths}));
});
test('previously absent bundle left by partial install is quarantined',t=>{
 const f=fixture(t);f.bundle(pre,'1.1.59');ok(f.run('preinstall'));f.bundle(post,version);
 assert.notEqual(f.run('postinstall').status,0);
 assert.equal(f.marker(pre),'1.1.59');assert.equal(fs.existsSync(path.join(f.root,post)),false);
 const recovered=fs.readdirSync(f.base).find(n=>n.startsWith('recovered-'));
 assert.equal(fs.readFileSync(path.join(f.base,recovered,'interrupted',post,'Contents/marker'),'utf8'),version);
});
test('read-only backup directory refuses fresh transaction without touching old bundle',t=>{
 const f=fixture(t);f.bundle(pre,'1.1.59');fs.mkdirSync(f.base,{recursive:true});fs.chmodSync(f.base,0o500);
 try {assert.notEqual(f.run('preinstall').status,0);assert.equal(f.marker(pre),'1.1.59');}
 finally {fs.chmodSync(f.base,0o700);}
});
test('signed production postinstall requires exact identity verification and preinstall rejects busy helper',()=>{
 const {preinstall,postinstall}=buildInstallerRecoveryScripts({version,teamId:'7N8BSMA684',signed:true,systemPaths:paths,requiredPaths:paths});
 assert.match(preinstall,/pgrep -x HyphaAppHelper/);
 assert.match(postinstall,/codesign --verify --deep --strict --all-architectures/);
 assert.match(postinstall,/CFBundleVersion CFBundleShortVersionString/);
});
test('package builder emits both scripts from shipped manifest and not destructive legacy removal',()=>{
 const source=fs.readFileSync(new URL('./build_kirin_hypha_pkg.mjs',import.meta.url),'utf8');
 assert.match(source,/writeRecoveryScripts\(scriptsDir, packageBundles\)/);
 assert.match(source,/buildInstallerRecoveryScripts\(/);
 assert.doesNotMatch(source,/function writePreinstall\(/);
});
test('interruption before manifest creation retires an empty transaction',t=>{
 const f=fixture(t);f.bundle(pre,'1.1.59');fs.mkdirSync(path.join(f.base,'active-empty'),{recursive:true});
 ok(f.run('preinstall'));assert.equal(f.active().length,1);assert.ok(fs.existsSync(path.join(f.base,'recovered-empty')));
});
test('unknown data in manifest-less transaction is not removed',t=>{
 const f=fixture(t);f.bundle(pre,'1.1.59');const bad=path.join(f.base,'active-unknown');fs.mkdirSync(bad,{recursive:true});fs.writeFileSync(path.join(bad,'unknown'),'keep');
 assert.notEqual(f.run('preinstall').status,0);assert.equal(f.marker(pre),'1.1.59');assert.equal(fs.readFileSync(path.join(bad,'unknown'),'utf8'),'keep');
});
test('unreadable home is not traversed or changed',t=>{
 const f=fixture(t);for(const p of paths)f.bundle(p,'1.1.59');const user='Users/unreadable/'+pre;f.bundle(user,'1.1.58');
 const h=path.join(f.root,'Users/unreadable');fs.chmodSync(h,0o000);
 try{const r=f.run('preinstall');ok(r);assert.match(r.stderr,/unreadable/);}
 finally{fs.chmodSync(h,0o700);}
 for(const p of paths)f.bundle(p,version);ok(f.run('postinstall'));assert.equal(f.marker(user),'1.1.58');
});
test('rollback trap is disabled at normal completion and never deletes original on recovery failure',()=>{
 const {preinstall}=buildInstallerRecoveryScripts({version,teamId:'7N8BSMA684',signed:true,systemPaths:paths,requiredPaths:paths});
 assert.match(preinstall,/trap 'rollback_on_exit "\$\?"' 0/);
 assert.match(preinstall,/trap - 0 HUP INT TERM\s+if/);
 assert.match(preinstall,/preserved backup: \$recovery_path/);
 assert.match(preinstall,/done\s+trap - 0 HUP INT TERM/);
});
test('same-volume system plugin folder link preserves link, upgrade and rollback',t=>{
 const f=fixture(t);const parent=path.dirname(path.join(f.root,pre));const actual=path.join(f.root,'linked-plugins');
 fs.mkdirSync(actual);fs.mkdirSync(path.dirname(parent),{recursive:true});fs.symlinkSync(actual,parent);
 for(const p of paths)f.bundle(p,'1.1.59');ok(f.run('preinstall'));
 f.bundle(pre,version);assert.notEqual(f.run('postinstall').status,0);
 for(const p of paths)assert.equal(f.marker(p),'1.1.59');assert.equal(fs.readlinkSync(parent),actual);
 ok(f.run('preinstall'));for(const p of paths)f.bundle(p,version);ok(f.run('postinstall'));assert.equal(f.active().length,0);
 assert.equal(f.marker(pre),version);assert.equal(fs.readlinkSync(parent),actual);
});
test('retargeted system folder link cannot restore into the new referent',t=>{
 const f=fixture(t);const parent=path.dirname(path.join(f.root,pre));const actual=path.join(f.root,'actual-a'),other=path.join(f.root,'actual-b');
 fs.mkdirSync(actual);fs.mkdirSync(other);fs.mkdirSync(path.dirname(parent),{recursive:true});fs.symlinkSync(actual,parent);
 for(const p of paths)f.bundle(p,'1.1.59');ok(f.run('preinstall'));
 fs.unlinkSync(parent);fs.symlinkSync(other,parent);
 for(const p of paths)f.bundle(p,'UNRELATED');
 assert.notEqual(f.run('postinstall').status,0);
 for(const p of paths)assert.equal(f.marker(p),'UNRELATED');
 const [active]=f.active();assert.ok(active);assert.equal(fs.readFileSync(path.join(f.base,active,'previous',pre,'Contents/marker'),'utf8'),'1.1.59');
});
test('alternate installation root may not resolve a system link to a different tree',t=>{
 const f=fixture(t), outside=fixture(t);const parent=path.dirname(path.join(f.root,pre)), actual=path.dirname(path.join(outside.root,pre));
 outside.bundle(pre,'UNRELATED');fs.mkdirSync(path.dirname(parent),{recursive:true});fs.symlinkSync(actual,parent);
 assert.notEqual(f.run('preinstall').status,0);assert.equal(outside.marker(pre),'UNRELATED');
});
test('a home with a linked plug-in folder is skipped as a whole, not half moved',t=>{
 const f=fixture(t);for(const p of paths)f.bundle(p,'1.1.59');
 const u='Users/qa/'+pre;const parent=path.dirname(path.join(f.root,u));const dest=path.join(f.root,'home-external');
 fs.mkdirSync(dest);fs.mkdirSync(path.dirname(parent),{recursive:true});fs.symlinkSync(dest,parent);
 f.bundle(u,'1.1.58');const r=f.run('preinstall');ok(r);assert.match(r.stderr,/unsupported location/);
 for(const p of paths)f.bundle(p,version);ok(f.run('postinstall'));assert.equal(f.marker(u),'1.1.58');
});

const externalPost='Library/Audio/Plug-Ins/VST3/POST Kirin Hypha.vst3';
function externalFixture(t){
 const f=fixture(t,[pre,externalPost],true);
 const pluginParent=path.dirname(path.join(f.root,externalPost)),disk=path.join(f.root,'external-root'),actual=path.join(disk,'plugins');
 fs.mkdirSync(actual,{recursive:true});fs.mkdirSync(path.dirname(pluginParent),{recursive:true});fs.symlinkSync(actual,pluginParent);
 f.bundle(pre,'1.1.59');f.bundle(externalPost,'1.1.59');
 const holds=()=>fs.readdirSync(disk).filter(n=>n.startsWith('.kirin-hypha-previous-'));
 return {...f,disk,actual,holds};
}
test('separate device mock: upgrade verifies and cleans both owned holds',t=>{
 const f=externalFixture(t);ok(f.run('preinstall'));
 assert.equal(f.holds().length,1);assert.equal(f.active().length,1);
 f.bundle(pre,version);f.bundle(externalPost,version);ok(f.run('postinstall'));
 assert.equal(f.marker(pre),version);assert.equal(f.marker(externalPost),version);assert.equal(f.holds().length,0);assert.equal(f.active().length,0);
});
test('separate device mock: incomplete new installation restores both previous bundles',t=>{
 const f=externalFixture(t);ok(f.run('preinstall'));f.bundle(pre,version);
 assert.notEqual(f.run('postinstall').status,0);assert.equal(f.marker(pre),'1.1.59');assert.equal(f.marker(externalPost),'1.1.59');
});
test('separate device mock: interrupted installation is recovered before new attempt',t=>{
 const f=externalFixture(t);ok(f.run('preinstall'));ok(f.run('preinstall'));
 f.bundle(pre,version);f.bundle(externalPost,version);ok(f.run('postinstall'));
 assert.equal(f.marker(pre),version);assert.equal(f.marker(externalPost),version);
});
test('separate device mock: missing volume preserves receipt and restores attached volume first',t=>{
 const f=externalFixture(t);ok(f.run('preinstall'));
 const moved=f.disk+'-detached';fs.renameSync(f.disk,moved);
 assert.notEqual(f.run('preinstall').status,0);assert.equal(f.marker(pre),'1.1.59');assert.equal(f.active().length,1);
 fs.renameSync(moved,f.disk);ok(f.run('preinstall'));f.bundle(pre,version);f.bundle(externalPost,version);ok(f.run('postinstall'));
 assert.equal(f.marker(pre),version);assert.equal(f.marker(externalPost),version);
});
test('separate device mock: unwritable hold parent refuses before any old bundle moves',t=>{
 const f=externalFixture(t);fs.chmodSync(f.disk,0o500);
 try{
  const result=f.run('preinstall');assert.notEqual(result.status,0);assert.match(result.stderr,/cannot create volume backup/);
  assert.equal(f.marker(pre),'1.1.59');assert.equal(f.marker(externalPost),'1.1.59');assert.equal(f.holds().length,0);
 }finally{fs.chmodSync(f.disk,0o700);}
});
// The shipped check once passed its requirement as a file name, so every signed install was refused.
// Run the generated command itself: a system tool must fail the requirement (3), not its syntax (1).
test('the signed bundle check runs its publisher requirement',{skip:process.platform!=='darwin'},()=>{
 const {postinstall}=buildInstallerRecoveryScripts({version,teamId:'7N8BSMA684',signed:true,systemPaths:paths,requiredPaths:paths});
 const command=postinstall.match(/^ *(\/usr\/bin\/codesign --verify --deep --strict --all-architectures \\\n.*?) "\$bundle" \|\| return 1$/ms)?.[1];
 assert.ok(command,'signed check is missing');
 const other=spawnSync('/bin/sh',['-c',`${command} /bin/ls`],{encoding:'utf8'});
 assert.equal(other.status,3,other.stderr);assert.match(other.stderr,/failed to satisfy specified code requirement/);
 assert.doesNotMatch(other.stderr,/invalid requirement|No such file/);
});
