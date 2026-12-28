import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
const read=p=>readFileSync(new URL('../'+p,import.meta.url),'utf8').replace(/\r\n/g,'\n');
test('a path-shaped name is not copied into a shared result',()=>{
 const v=read('crates/kirin_measure/src/measure_export_label.rs'),io=read('crates/kirin_measure/src/measure_export_local_io.rs'),auto=read('crates/kirin_measure/src/measure_auto_file_encode.rs');
 assert.match(v,/pub\(crate\) fn share_visible_label[\s\S]*?"\/users\/"/);
 assert.match(io,/share_visible_label\(&doc.pair_name\)/);
 assert.match(auto,/pair_name: crate::measure_export::share_visible_label\(name\)/);
});
test('captures drop textual and EXIF chunks, AUTO keeps its own identity chunk',()=>{
 const p=read('juce_shell/src/HyphaCapturePngFile.h'),a=read('juce_shell/src/PluginEditorCapture.cpp'),r=read('crates/kirin_measure/src/measure_result_png_metadata.rs');
 assert.match(p,/! kind \("tEXt"\) && ! kind \("iTXt"\) && ! kind \("zTXt"\) && ! kind \("eXIf"\)/);
 assert.match(p,/if \(! stripCaptureMetadata \(encoded.getData\(\), encoded.getDataSize\(\), clean\)\)/);
 assert.match(p,/stream.write \(clean.getData\(\), clean.getSize\(\)\)/);
 assert.match(a,/stripCaptureMetadata \(pngBytes.getData\(\), pngBytes.getSize\(\), clean\)/);
 assert.match(a,/expectedWork, std::move \(clean\), std::move \(descriptor\)/);
 assert.match(r,/!matches!\(kind, b"iTXt" \| b"tEXt" \| b"zTXt" \| b"eXIf"\)/);
});
