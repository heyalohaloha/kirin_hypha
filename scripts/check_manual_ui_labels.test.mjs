import assert from 'node:assert/strict';
import test from 'node:test';
import {auditManualLabels} from './check_manual_ui_labels.mjs';
test('manual exact UI label and procedural order contracts are synchronized',()=>{
 assert.deepEqual(auditManualLabels(),[]);
});
