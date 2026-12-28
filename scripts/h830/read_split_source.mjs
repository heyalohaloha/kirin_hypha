// Read exactly the lexical source relocation made by H830. No recursive or arbitrary includes.
import {readFileSync as rawRead} from 'node:fs';
import {resolve,relative,dirname,basename} from 'node:path';
import {fileURLToPath} from 'node:url';
const root=fileURLToPath(new URL('../../',import.meta.url));
const fragments=Object.freeze({
  "crates/kirin_hypha_ffi/src/lib.rs": "crates/kirin_hypha_ffi/src/ffi_admission_contract_tests_part.rs",
  "crates/kirin_hypha_ffi/src/measure_product_handoff.rs": "crates/kirin_hypha_ffi/src/measure_product_handoff_continuation.rs",
  "crates/kirin_hypha_ffi/src/measure_signal_product.rs": "crates/kirin_hypha_ffi/src/measure_signal_product_next_part.rs",
  "crates/kirin_hypha_ffi/src/spectrum_view_abi.rs": "crates/kirin_hypha_ffi/src/spectrum_view_marks_low_peaks.rs",
  "crates/kirin_hypha_ffi/src/time_snapshot_ffi.rs": "crates/kirin_hypha_ffi/src/time_snapshot_pair_components.rs",
  "crates/kirin_measure/src/measure_export_tests.rs": "crates/kirin_measure/src/measure_export_recorded_prefix_tests.rs",
  "crates/kirin_measure/src/measure_probe_qualification.rs": "crates/kirin_measure/src/measure_probe_approved_route_methods.rs",
  "crates/kirin_measure/src/measure_result_bundle.rs": "crates/kirin_measure/src/measure_result_bundle_session.rs",
  "crates/kirin_measure/src/measure_thread.rs": "crates/kirin_measure/src/measure_thread_time_conversions.rs",
  "crates/kirin_measure/src/plugin_data.rs": "crates/kirin_measure/src/plugin_data_latest_json.rs",
  "crates/kirin_measure/src/record_writer.rs": "crates/kirin_measure/src/record_writer_shutdown.rs",
  "crates/kirin_hypha_ffi/include/kirin_hypha_ffi.h": "crates/kirin_hypha_ffi/include/kirin_hypha_meter_history_access_part.h",
  "juce_shell/src/PluginProcessorAnalysis.cpp": "juce_shell/src/PluginProcessorAnalysisTypedPart.h",
  "juce_shell/src/HyphaJapaneseObservatory.cpp": "juce_shell/src/HyphaJapaneseObservatoryPairEntries.h",
  "juce_shell/src/PluginProcessorService.cpp": "juce_shell/src/PluginProcessorServiceTimerPart.h",
  "juce_shell/src/PluginEditor.h": "juce_shell/src/PluginEditorSizeNoticeMembers.h",
  "juce_shell/src/HyphaObservatoryMeasure.h": "juce_shell/src/HyphaObservatoryMeasureAbLayoutPart.h",
  "juce_shell/src/PluginEditorLifecycle.cpp": "juce_shell/src/PluginEditorLifecycleWatchPart.h",
  "juce_shell/src/PluginProcessor.h": "juce_shell/src/PluginProcessorPersistedHostMembers.h",
  "juce_shell/src/HyphaObservatoryView.h": "juce_shell/src/HyphaObservatoryLayoutAccessors.h",
  "juce_shell/src/HyphaReferenceAppEntry.h": "juce_shell/src/HyphaReferenceAppEntryDimensionsPart.h",
  "juce_shell/src/HyphaJapaneseReference.cpp": "juce_shell/src/HyphaJapaneseReferenceAccessEntries.h",
  "juce_shell/src/live_compare/LiveCompareSession.h": "juce_shell/src/live_compare/LiveCompareRendererMembers.h",
  "juce_shell/src/measure/MeasureLayout.h": "juce_shell/src/measure/MeasureLayoutAutoInventoryTextPart.h",
  "juce_shell/tests/MetricSharedZeroTest.cpp": "juce_shell/tests/MetricSharedZeroSlowClearPart.h"
});
export function readSplitSource(file, options='utf8'){
 const text=rawRead(file,options);
 if(typeof text!=='string') return text;
 const abs=file instanceof URL?fileURLToPath(file):resolve(file);
 const key=relative(root,abs).replaceAll('\\','/');
 const part=fragments[key];if(!part)return text;
 const name=basename(part),directive=key.endsWith('.rs')?'include!("'+name+'");\n':'#include "'+name+'"\n';
 const count=text.split(directive).length-1;
 if(count===0)return text; // original unsplit source still tested
 if(count!==1)throw new Error('duplicate relocation: '+key);
 const fragment=resolve(root,part);
 if(dirname(fragment)!==dirname(abs))throw new Error('relocation must stay sibling');
 return text.replace(directive,rawRead(fragment,'utf8'));
}
