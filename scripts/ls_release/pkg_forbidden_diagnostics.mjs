import fs from 'node:fs';
import path from 'node:path';
import { TRIAL_COMMITS } from './release_source_identity.mjs';

// Production packaging rejects qualification-only names and personal paths in text metadata.
const TEXT_METADATA = /[.](?:plist|json|xml|ini|txt|md|cmake)$/i;
export function rejectPersonalMetadata(bytes) {
  const content = bytes.toString('utf8').replace(/\\\\/g, '\\').replace(/\\/g, '/');
  if (/(?:^|[^A-Za-z0-9])(?:[A-Z]:)?\/Users\/(?!Shared(?:[/"'\s]|$)|Public(?:[/"'\s]|$)|<user>(?:[/"'\s]|$))[^/"'\s]+/im.test(content)) {
    throw new Error('Personal build path in shipping metadata');
  }
}
// Existing signed/source-identity checks still decide whether actual binaries qualify.
export function rejectU07qPayload(root) {
  function visit(dir) {
    for (const entry of fs.readdirSync(dir, { withFileTypes: true })) {
      const member = path.join(dir, entry.name);
      if (/^(?:lib)?kirinu07qbridge(?:[.].*)?$/i.test(entry.name)
          || /hypha.*u07q.*[.](?:component|vst3|aaxplugin|app)$/i.test(entry.name)
          || /app[_ -]ref[_ -]trial/i.test(entry.name)) {
        throw new Error('Qualification-only bundle member in the production PKG: ' + path.relative(root, member));
      }
      // Code-sign/contract checks govern ordinary macOS framework aliases.
      // Do not inspect symlink targets here.
      if (entry.isDirectory()) visit(member);
      else if (entry.isFile() && TEXT_METADATA.test(entry.name)) rejectPersonalMetadata(fs.readFileSync(member));
    }
  }
  visit(root);
}

// An additional deny-only check. A matching source stamp rejects a binary;
// absence of a stamp does not establish candidate identity or signature.
export function rejectKnownTrialBinary(file) {
  const markers=TRIAL_COMMITS.map(s=>Buffer.from(s,'ascii'));
  const fd=fs.openSync(file,'r');
  try {
    const buffer=Buffer.alloc(65536), overlap=Math.max(...markers.map(m=>m.length))-1;
    let previous=Buffer.alloc(0), n;
    while((n=fs.readSync(fd,buffer,0,buffer.length,null))>0){
      const data=Buffer.concat([previous,buffer.subarray(0,n)]);
      if(markers.some(marker=>data.includes(marker)))throw new Error('Qualification-only build identity in production binary');
      previous=Buffer.from(data.subarray(Math.max(0,data.length-overlap)));
    }
  } finally { fs.closeSync(fd); }
}
