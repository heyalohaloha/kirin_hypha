import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import test from 'node:test';

const source = readFileSync(new URL('../juce_shell/src/app_compare/PostHelperLifecycle.h', import.meta.url), 'utf8');
const rows = [...source.matchAll(/\{Phase::(\w+), Event::(\w+), Phase::(\w+), (\w+)\}/g)];
const cases = [...source.matchAll(/case Event::(\w+):\s+return finish\(Reason::(\w+)\);/g)];
const retire = new Map(cases.map(([, event, reason]) => [event, reason]));
const table = new Map(rows.map(([, from, event, to, action]) => [[from, event].join(':'), { to, action }]));

function session() {
  let lastEpoch = 0;
  let phase = 'idle';
  return (epoch, event) => {
    if (event === 'startVerified') {
      if (phase !== 'idle' || epoch === 0 || epoch <= lastEpoch) return { phase };
      lastEpoch = epoch;
    } else if (!lastEpoch || epoch !== lastEpoch) return { phase };

    if (phase !== 'retiring' && phase !== 'idle' && retire.has(event)) {
      phase = 'retiring';
      return { phase, action: 'restoreA|retire', reason: retire.get(event) };
    }
    const transition = table.get([phase, event].join(':'));
    if (!transition) return { phase };
    phase = transition.to;
    return { phase, action: transition.action };
  };
}
const start = (send, epoch = 1) => send(epoch, 'startVerified');
const listening = send => {
  start(send);
  send(1, 'helloVerified');
  send(1, 'sourceChosen');
  send(1, 'startChosen');
  send(1, 'audioReady');
  send(1, 'outputObserved');
};

test('only verified launch on a fresh lifetime requests one helper', () => {
  assert.match(source, /phase != Phase::idle \|\| epoch == 0 \|\| epoch <= lastEpoch/);
  const send = session();
  assert.deepEqual(start(send, 0), { phase: 'idle' });
  assert.deepEqual(start(send), { phase: 'starting', action: 'launch' });
  assert.deepEqual(start(send, 2), { phase: 'starting' });
});
test('helper hello, selected source and audible-ready are separate, in-order decisions', () => {
  assert.equal(table.size, rows.length);
  assert.deepEqual(rows.filter(row => row[4] === 'allowE').map(row => row.slice(1, 4)), [['preparing', 'audioReady', 'armed']]);
  const send = session();
  start(send);
  assert.deepEqual(send(1, 'audioReady'), { phase: 'starting' });
  assert.deepEqual(send(1, 'helloVerified'), { phase: 'choosing', action: 'choose' });
  assert.deepEqual(send(1, 'sourceChosen'), { phase: 'ready', action: 'noAction' });
  assert.deepEqual(send(1, 'audioReady'), { phase: 'ready' });
  assert.deepEqual(send(1, 'startChosen'), { phase: 'preparing', action: 'prepare' });
  assert.deepEqual(send(1, 'outputObserved'), { phase: 'preparing' });
  assert.deepEqual(send(1, 'audioReady'), { phase: 'armed', action: 'allowE' });
  assert.deepEqual(send(1, 'outputObserved'), { phase: 'listening', action: 'noAction' });
});
test('stop restores A and disallows new launch before retirement completes', () => {
  assert.match(source, /return \{phase, restoreA \| retire, reason\};/);
  const send = session();
  listening(send);
  assert.deepEqual(send(1, 'stop'), { phase: 'retiring', action: 'restoreA|retire', reason: 'stopped' });
  assert.deepEqual(start(send, 2), { phase: 'retiring' });
  send(1, 'quiescent');
  assert.deepEqual(start(send, 1), { phase: 'idle' });
  assert.deepEqual(start(send, 2), { phase: 'starting', action: 'launch' });
});
test('confirmed permission rejection and unclassified launch failure are not interchangeable', () => {
  for (const [event, reason] of [['permissionDenied', 'permission'], ['launchFailed', 'startFailure'], ['timedOut', 'deadline']]) {
    const send = session();
    start(send);
    assert.deepEqual(send(1, event), { phase: 'retiring', action: 'restoreA|retire', reason });
    assert.deepEqual(send(1, 'audioReady'), { phase: 'retiring' });
  }
});
test('helper close, expired endpoint and callbacks from a stale lifetime cannot expose E', () => {
  assert.match(source, /lastEpoch == 0 \|\| epoch != lastEpoch/);
  for (const [event, reason] of [['helperClosed', 'closed'], ['ownerLost', 'owner'], ['returnRequested', 'returned']]) {
    const send = session();
    listening(send);
    assert.deepEqual(send(2, event), { phase: 'listening' });
    assert.deepEqual(send(1, event), { phase: 'retiring', action: 'restoreA|retire', reason });
    assert.deepEqual(send(1, 'audioReady'), { phase: 'retiring' });
  }
});

test('the REF adapter never describes an armed route as already audible', () => {
  const ref = readFileSync(new URL('../juce_shell/src/app_compare/PostHelperRefControl.h', import.meta.url), 'utf8');
  assert.match(ref, /enum class PostAppAction \{ choose, start, change, returnToA, stop \}/);
  assert.match(ref, /Phase phase = Phase::hidden/);
  assert.match(ref, /bool aOutputConfirmed = false/);
  assert.match(ref, /Control::Phase::armed: return Phase::matching/);
  assert.match(ref, /Control::Phase::listening: return Phase::listening/);
  assert.match(ref, /Control::Phase::retiring: return Phase::recovering/);
});
