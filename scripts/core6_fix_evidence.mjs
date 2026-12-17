import { readFileSync } from 'node:fs';
// Read the completed official CTest invocation. No test, assertion, or timeout is changed.
const lines = readFileSync('target/hypha-release-native-tests/Testing/Temporary/LastTest.log', 'utf8').split('\n');
const rows = lines.filter(line => /^Blind answerability row=3\b/.test(line));
for (const row of rows) console.log(row);
const keys = new Set(rows.map(row => {
  const mode = row.match(/\bquiet=([01])\b/)?.[1];
  const assignment = row.match(/\bsyntheticAssignment=([01])\b/)?.[1];
  if (mode === undefined || assignment === undefined
    || !['played=3', 'answered=1', 'revealed=1', 'wrongPCMFrames=0'].every(field => row.split(' ').includes(field)))
    throw new Error('CORE6 row3 did not satisfy the required evidence');
  return mode + '/' + assignment;
}));
if (rows.length !== 4 || keys.size !== 4)
  throw new Error('CORE6 row3 requires all four unique quiet/assignment cases');
