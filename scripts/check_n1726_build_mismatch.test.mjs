import {test} from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync,mkdtempSync,writeFileSync,rmSync} from 'node:fs';
import {join} from 'node:path';
import {tmpdir} from 'node:os';
import {spawnSync} from 'node:child_process';
const p=n=>readFileSync(new URL('../juce_shell/src/'+n,import.meta.url),'utf8');
test('registry refuses version mismatch and records only exact rejected PRE; fresh same build clears',()=>{
 const r=p('signal/ProductRegistry.cpp');
 assert.match(r,/if \(std::strcmp \(id.build,[\s\S]*?if \(! id.post\) rejectedBuild.remember \(id.project, id.instance,[\s\S]*?return admission_diag::reject \("PAIR_BUILD_MISMATCH"\)/);
 assert.match(r,/if \(! id.post\) rejectedBuild.clear \(id.project, id.instance\)/);
 assert.match(r,/pre == members.end\(\) && rejectedBuild.recent \(spec.project, spec.preId,[\s\S]*?reject \("PAIR_BUILD_MISMATCH"\)/);
});
test('distinct known version problem, ordinary missing ABI remains identity, JA and EN text',()=>{
 const f=p('signal/MeasureAdmissionFeedback.h');
 assert.match(f,/PAIR_BUILD_MISMATCH"\) return "BLOCKED PRE POST BUILD MISMATCH"/);
 assert.match(p('signal/ProductBlockMessage.h'),/PAIR_BUILD_MISMATCH[\s\S]*?BLOCKED PRE POST BUILD MISMATCH/);
 const l=p('measure/MeasureLayout.h');assert.ok(l.includes('PRE and POST are different versions. Quit and reopen the DAW. If it stays, install Hypha again.'));
 assert.match(p('HyphaJapaneseMeasureStops.cpp'),/PREとPOSTの版が違う\\nDAWを開き直し、直らなければHyphaを入れ直す/);
 assert.match(p('HyphaObservatoryMeasure.h'),/noticeLongPreparation \(ready, blocker\); controlBlock = std::move \(blocker\)/);
});
test('actual bounded memory + presentation helpers, no audio control',()=>{
 assert.match(p('signal/MeasureAdmissionFeedback.h'),/longPreparationFeedback/);
 const root=new URL('../juce_shell/src/signal/',import.meta.url).pathname;
 const d=mkdtempSync(join(tmpdir(),'n1726-'));try{
 const f=join(d,'test.cpp'),exe=join(d,'test');writeFileSync(f,[
 '#include "ProductBuildMismatchNotice.h"','#include "MeasureAdmissionFeedback.h"','#include <cassert>','#include <iostream>',
 'using namespace hypha::signal_product;int main(){BuildMismatchNotice n;unsigned i=0;',
 'assert(!n.recent("p","a",1));++i; n.remember("p","a",100); assert(n.recent("p","a",101));++i;',
 'assert(!n.recent("p","b",101));++i;assert(!n.recent("q","a",101));++i;',
 'assert(!n.recent("p","a",99));++i;assert(!n.recent("p","a",20000000100ULL));++i;',
 'n.clear("p","a");assert(!n.recent("p","a",101));++i;',
 'n.remember("","a",1);assert(!n.recent("","a",1));++i;',
 'for(unsigned k=0;k<40;k++)n.remember("p",std::to_string(k),k+1000);assert(!n.recent("p","0",1040));++i;assert(n.recent("p","39",1040));++i;',
 'assert(std::string_view(stoppedRegistryFeedback("PAIR_BUILD_MISMATCH"))=="BLOCKED PRE POST BUILD MISMATCH");++i;',
 'assert(std::string_view(stoppedRegistryFeedback("ABI"))=="BLOCKED IDENTITY");++i;',
 'assert(longPreparationFeedback(true,19999,"BLOCKED PAIR").empty());++i;',
 'assert(longPreparationFeedback(false,30000,"BLOCKED PAIR").empty());++i;',
 'for(auto p:{"BLOCKED PAIR","BLOCKED PLAYING","BLOCKED CLOCK"}){assert(longPreparationFeedback(true,20000,p)==p);++i;}',
 'assert(longPreparationFeedback(true,20000,"BLOCKED ADMISSION")=="BLOCKED PREPARATION LONG");++i;',
 'std::cout<<i<<"/"<<i<<" build and notice cases\\n";}'
 ].join('\n'));const cc=spawnSync('clang++',['-std=c++17','-fsanitize=address,undefined','-I'+root,f,'-o',exe],{encoding:'utf8'});assert.equal(cc.status,0,cc.stderr);
 const run=spawnSync(exe,[],{encoding:'utf8'});assert.equal(run.status,0,run.stderr);assert.match(run.stdout,/18\/18/);console.log(run.stdout.trim());
 }finally{rmSync(d,{recursive:true,force:true});}
});
