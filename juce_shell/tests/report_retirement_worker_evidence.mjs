// Print only the measured worker observations from the just-finished native CTest run.
import { readFileSync } from 'node:fs';

const log = readFileSync('target/hypha-release-native-tests/Testing/Temporary/LastTest.log', 'utf8');
const samples = [...log.matchAll(/^retirement-worker scenario=(decoder-held|copy-committed|copy-cancelled) blocks=(\d+) elapsed_us=(\d+) output=([AV])$/gm)];
const expected = new Map([['decoder-held', 'V'], ['copy-committed', 'V'], ['copy-cancelled', 'A']]);
for (const [line, scenario, blocks, elapsed, output] of samples) {
  if (expected.get(scenario) !== output || Number(blocks) < 2 || Number(elapsed) >= 3000000)
    throw new Error('Unexpected retirement worker evidence: ' + line);
  expected.delete(scenario);
  console.log(line);
}
if (expected.size !== 0) throw new Error('Missing retirement worker measurements: ' + [...expected.keys()].join(', '));
