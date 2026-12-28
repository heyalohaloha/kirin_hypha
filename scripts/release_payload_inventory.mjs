import fs from 'node:fs';
import path from 'node:path';
import crypto from 'node:crypto';
import {spawnSync} from 'node:child_process';
import {pathToFileURL} from 'node:url';
// Input is an explicitly selected package file or an already-expanded QA tree.
// Never executes the package and does not follow links.
export function inventory(root){
 root=path.resolve(root);
 const out=[];
 function visit(file){
  const s=fs.lstatSync(file),relative=path.relative(root,file)||path.basename(file);
  if(s.isSymbolicLink()){out.push({file:relative,kind:'symlink',bytes:s.size,sha256:null,architecture:'not followed'});return;}
  if(s.isDirectory()){for(const child of fs.readdirSync(file).sort())visit(path.join(file,child));return;}
  if(!s.isFile())throw new Error('Unsupported payload member');
  const digest=crypto.createHash('sha256'),fd=fs.openSync(file,'r'),buffer=Buffer.alloc(65536);
  try{let n;while((n=fs.readSync(fd,buffer,0,buffer.length,null)))digest.update(buffer.subarray(0,n));}finally{fs.closeSync(fd);}
  const after=fs.statSync(file);if(after.size!==s.size||after.mtimeMs!==s.mtimeMs||after.ino!==s.ino)throw Error('Payload changed during read');
  const identify=spawnSync('file',['-b',file],{encoding:'utf8',stdio:['ignore','pipe','ignore']});
  out.push({file:relative,kind:'file',bytes:s.size,sha256:digest.digest('hex'),
    architecture:identify.status===0?identify.stdout.trim():'unavailable'});
 }
 visit(root);return out;
}
if(process.argv[1]&&import.meta.url===pathToFileURL(process.argv[1]).href){
 if(process.argv.length!==3)throw Error('usage: release_payload_inventory.mjs <package file or expanded QA tree>');
 console.log(JSON.stringify(inventory(process.argv[2]),null,2));
}
