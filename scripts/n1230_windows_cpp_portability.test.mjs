import assert from 'node:assert/strict';
import {readFileSync,readdirSync} from 'node:fs';
import {test} from 'node:test';
const read = p => readFileSync(new URL('../juce_shell/'+p,import.meta.url),'utf8');
test('native cadence POD has explicit std dependencies and is safe under standalone SDK macros',()=>{
 const h=read('src/signal/ProductStoppedCadenceRegistryV2.h');
 assert.match(h,/include <array>/);assert.match(h,/include <limits>/);
 assert.match(h,/is_standard_layout_v<CadenceDiscoveryV2> && std::is_trivially_copyable_v<CadenceDiscoveryV2>/);
 assert.match(h,/\(std::max\)\(next\+1,now\)/);
 assert.match(read('tests/isolated/ProductStoppedCadenceRegistryV2.cpp'),/#define max\(a,b\) unexpected_windows_sdk_max_macro/);
});
test('Windows PID and Mac-only HAL features stay in their compiler branches',()=>{
 const c=read('src/signal/ProductConfirmedBufferController.h'), b=read('src/signal/ProductControllerObserve.h');
 assert.match(c,/#if JUCE_WINDOWS[^]+_getpid\(\)[^]+#else[^]+getpid\(\)/);
 assert.match(b,/#if JUCE_MAC[^]+__builtin_available \(macOS 14\.2, \*\)/);
 assert.match(read('CMakeLists.txt'),/if\(WIN32\)[^]+NOMINMAX=1/);
});
// windef.h は near・far・pascal・cdecl を、rpcndr.h は small・hyper を空や別の字に置き換える。変数の名に使うと Windows だけで組めない。
test('製品の source は Windows の見出しが置き換える名を変数に使わない',()=>{
 const root=new URL('../juce_shell/src/',import.meta.url);
 const bad=[];
 for(const file of readdirSync(root,{recursive:true})){
  if(!/\.(h|cpp|mm)$/.test(file)) continue;
  read('src/'+file).split('\n').forEach((line,i)=>{
   const code=line.replace(/"(?:[^"\\]|\\.)*"/g,'""').replace(/\/\/.*/,'');
   if(/^\s*\*/.test(code)) return;
   if(/(?:^|[^\w.#>:-])(?:near|far|pascal|cdecl|small|hyper)\s*(?:=|;|\[|\)|,|\()/.test(code)) bad.push(`${file}:${i+1}`);
  });
 }
 assert.deepEqual(bad,[]);
});
