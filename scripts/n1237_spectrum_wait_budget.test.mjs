import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {test} from 'node:test';
const read=p=>readFileSync(new URL('../'+p,import.meta.url),'utf8');
test('the isolated test waits for specific real exchange ticks and advances only the fixture clock',()=>{
 const s=read('crates/kirin_measure/src/spectrum_exchange_integration_isolated_tests.rs');
 assert.doesNotMatch(s,/\bsleep\s*\(/);
 assert.match(s,/request_exchange_tick_for_test\(\)[^]+wait_exchange_tick_for_test\(ticket, EVENTUAL\)/);
 assert.match(s,/use_test_clock\(&clock\)[^]+REQUEST_RENEW_INTERVAL[^]+same owner must renew/);
 assert.match(s,/hidden POST extended this lease[^]+await_exchange\(&pre\)[^]+validated_request\([^]+is_none\(\)/);
 assert.match(s,/6\.0206\)\.abs\(\) < 0\.05/);
});
