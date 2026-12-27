import {test} from 'node:test';
import assert from 'node:assert/strict';
import {mkdtempSync, writeFileSync, rmSync} from 'node:fs';import {readSplitSource as readFileSync} from './h830/read_split_source.mjs';
import {join} from 'node:path';
import {tmpdir} from 'node:os';
import {spawnSync} from 'node:child_process';
const p=n=>readFileSync(new URL('../juce_shell/src/signal/'+n,import.meta.url),'utf8');
test('both original host stamps required before nextStage; old lease remains inspectable not ready',()=>{
 const r=p('ProductRegistry.cpp')+p('ProductRegistryCollect.h'),e=p('ProductEndpoint.cpp');
 assert.match(r,/successorEvidenceReady \(live_compare::callbackWallNanos\(\), source->second.hostEvidenceAt, receiver->second.hostEvidenceAt\)[\s\S]*?if \(! ready\) continue;[\s\S]*?pair->stageTake \(work, stageResult\)/);
 assert.match(r,/op == inspect && p->live\(\)[\s\S]*?boundaryWaiting == l->run[\s\S]*?out->available = 1; out->started = 1;\s*return 1;/);
 assert.match(e,/if \(changed && stopLease.action && module\)[\s\S]*?module->api->revoke \(&stopLease\)[\s\S]*?observeHost \(serial, changed \? 0 : hostEvidenceAt.load\(\)\);\s*module->api->collectRetired\(\)/);
 assert.match(p('ProductEndpoint.h'),/const bool late = ! post && ! inFlight.sounding \(p.lease.run\) && evidenceExpired \(now, evidence\)/);
 assert.match(p('ProductSignalApi.h'),/bridgeVersion = 3;[\s\S]*?api->structSize == sizeof \(SignalBridgeV1\)/);
});
test('real constexpr boundary predicate at both pause lengths and all refresh orders; zero/future/exact expiry rejected',()=>{
 assert.match(p('ProductEvidenceGrace.h'),/constexpr bool successorEvidenceReady/);
 const dir=mkdtempSync(join(tmpdir(),'n1727-')); try{
 const cpp=join(dir,'check.cpp'),bin=join(dir,'check');
 const header=new URL('../juce_shell/src/signal/ProductEvidenceGrace.h',import.meta.url).pathname;
 writeFileSync(cpp,[
 '#include "'+header+'"','#include <cassert>','#include <iostream>','#include <initializer_list>',
 'using namespace hypha::signal_product; int main(){unsigned n=0;for(auto stall:{2500000000ULL,9000000000ULL})for(int order=0;order<3;order++){',
 'const auto old=1000000000ULL, now=old+stall; assert(!successorEvidenceReady(now,old,old)); ++n;',
 'if(order==0)assert(!successorEvidenceReady(now,old,now)); if(order==1)assert(!successorEvidenceReady(now,now,old)); if(order!=2)++n;',
 'assert(successorEvidenceReady(now,now,now));++n;}',
 'assert(!successorEvidenceReady(4000000000ULL,2000000000ULL,4000000000ULL));++n;',
 'assert(!successorEvidenceReady(4000000000ULL,0,4000000000ULL));++n;',
 'assert(!successorEvidenceReady(4000000000ULL,4000000001ULL,4000000000ULL));++n;',
 'assert(successorEvidenceReady(4000000000ULL,2000000001ULL,4000000000ULL));++n;',
 'static_assert(unreadableGraceNs==2000000000ULL && inFlightGraceNs==10000000000ULL);',
 'std::cout<<n<<"/"<<n<<" actual constexpr cases\\n";}'
 ].join('\n'));
 const cc=spawnSync('clang++',['-std=c++17','-fsanitize=address,undefined',cpp,'-o',bin],{encoding:'utf8'});assert.equal(cc.status,0,cc.stderr);
 const run=spawnSync(bin,[],{encoding:'utf8'});assert.equal(run.status,0,run.stderr);assert.match(run.stdout,/20\/20/);console.log(run.stdout.trim());
 }finally{rmSync(dir,{recursive:true,force:true});}
});
