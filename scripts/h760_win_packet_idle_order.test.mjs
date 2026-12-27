import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import {execFileSync} from 'node:child_process';
const prefix='juce_shell/src/app_compare/';
const read=n=>process.env.H760_BASE
 ? execFileSync('git',['-C',process.env.H760_SOURCE,'show',process.env.H760_BASE+':'+prefix+n],{encoding:'utf8'})
 : fs.readFileSync(new URL('../'+prefix+n,import.meta.url),'utf8');
test('Windows event drains timestamp-current packet before 3s idle decision',()=>{
 const source=read('PostAppWinCapture.cpp');
 const loop=source.slice(source.indexOf('bool receivedPayload = false;'));
 const event=loop.indexOf('const auto waited = WaitForSingleObject');
 const timeout=loop.indexOf('winPacketIdleExpired');
 assert.ok(event>=0 && timeout>event,'do not expire before examining a ready event');
 assert.match(loop,/waited == WAIT_TIMEOUT\)\s*\{\s*if \(cancel.load\(\)\) return End::stopped;\s*if \(winPacketIdleExpired/);
 assert.match(loop,/if \(result == WinAppPacketResult::dropped\) continue;[\s\S]*lastPacket = GetTickCount64\(\)/);
 assert.match(loop,/if \(!cancel.load\(\) && winPacketIdleExpired/);
});
test('idle threshold/quiet gate unchanged and stale/recovery guards unchanged',()=>{
 const p=read('WinAppPacketContinuity.h');
 assert.match(p,/return received && nowMs - lastMs > 3000/);
 assert.match(p,/ageLimit100ns = 2'000'000/);
 assert.match(p,/recoveryLimitNs = 800'000'000/);
 assert.match(p,/if \(recoveryExpired \(nowNs\)\) return \{Result::ended, End::timeout\}/);
 const c=read('PostAppWinCapture.cpp');
 assert.match(c,/if \(stream.continuity.recoveryExpired \(live_compare::callbackWallNanos\(\)\)\) return End::timeout/);
 assert.match(c,/if \(! route.armedForIngress \(epoch\)\) return End::unavailable/);
});
