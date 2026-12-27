import fs from 'node:fs';
import path from 'node:path';
import os from 'node:os';
import assert from 'node:assert/strict';
import test from 'node:test';
import * as zip from './build_kirin_hypha_windows_vst3_zip.mjs';
const source=fs.readFileSync(new URL('./build_kirin_hypha_windows_vst3_zip.mjs',import.meta.url),'utf8');
const old=source.match(/function readCargoVersion\(\) \{([\s\S]+?)\n\}/)?.[1];
function readVersion(root){if(zip.readFallbackPackageVersion)return zip.readFallbackPackageVersion(root);assert.ok(old);return new Function('fs','path','ROOT',old)(fs,path,root);}
function fixture(t){const root=fs.mkdtempSync(path.join(os.tmpdir(),'h753-test-only-version-'));t.after(()=>fs.rmSync(root,{recursive:true,force:true}));const put=(rel,content)=>{const p=path.join(root,rel);fs.mkdirSync(path.dirname(p),{recursive:true});fs.writeFileSync(p,content);};const manifest=(role,v)=>put(`crates/${role}/Cargo.toml`,`[package]\nname = "${role}"\nversion = "${v}"\n`);const lock=(pre,post)=>put('Cargo.lock',`version = 4\n\n[[package]]\nname = "hypha_pre"\nversion = "${pre}"\n\n[[package]]\nname = "hypha_post"\nversion = "${post}"\n`);manifest('hypha_pre','1.1.60');manifest('hypha_post','1.1.60');lock('1.1.60','1.1.60');return {root,manifest,lock};}
test('fallback ZIP refuses PRE/POST manifest drift',t=>{const f=fixture(t);assert.equal(readVersion(f.root),'1.1.60');f.manifest('hypha_post','1.1.59');assert.throws(()=>readVersion(f.root),/PRE .*POST/);});
test('fallback ZIP refuses local lock drift',t=>{const f=fixture(t);f.lock('1.1.60','1.1.59');assert.throws(()=>readVersion(f.root),/Cargo\.lock hypha_post/);});
