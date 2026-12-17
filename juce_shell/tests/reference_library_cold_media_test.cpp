// 外付けの音源への最初の自動の読みを、本物の Reference の画面まで保留する試験（reference_library_test.cpp から分けた）。
#include "ReferenceControllerTestAccess.h"
#include "reference_runtime_v2_analysis_test_support.h"
#include <functional>
#include <cstring>
#include "reference_rt_probe.h"
#include "../src/reference_audition/ReferenceComparisonController.h"
#include "../src/reference_audition/ReferenceSourceFile.h"
#include "../src/reference_audition/ReferenceInitialMediaPolicy.h"
namespace
{
enum class Format { wrapperType_Undefined, wrapperType_AudioUnit, wrapperType_VST3, wrapperType_AAX };
using ref::deferInitialReferenceMedia;
using ref::probeReferenceSongFiles;
static_assert (deferInitialReferenceMedia (true, true, Format::wrapperType_AudioUnit));
static_assert (deferInitialReferenceMedia (true, true, Format::wrapperType_VST3));
static_assert (deferInitialReferenceMedia (true, true, Format::wrapperType_AAX));
static_assert (!deferInitialReferenceMedia (true, false, Format::wrapperType_AudioUnit));
static_assert (!deferInitialReferenceMedia (true, false, Format::wrapperType_VST3));
static_assert (!deferInitialReferenceMedia (true, false, Format::wrapperType_AAX));
static_assert (!deferInitialReferenceMedia (false, true, Format::wrapperType_AudioUnit));
static_assert (!deferInitialReferenceMedia (false, true, Format::wrapperType_VST3));
static_assert (!deferInitialReferenceMedia (false, true, Format::wrapperType_AAX));
static_assert (!deferInitialReferenceMedia (true, true, Format::wrapperType_Undefined));
static_assert (!probeReferenceSongFiles (false, true, true));
static_assert (!probeReferenceSongFiles (true, true, false)); // C/V need no B file probes.
static_assert (probeReferenceSongFiles (true, true, true));
static_assert (probeReferenceSongFiles (true, false, false)); // Legacy Windows.
}

void testReferenceColdMediaDeferral (const juce::File& root);
void testReferenceColdMediaDeferral (const juce::File& root)
{
    ref::ReferenceComparisonController cold (root, {}, {}, {}, {}, {}, true);
    const auto probes = ref::revision_detail::pathChecksForTest.load();
    cold.configure ({"abc-cold-post", {}, 42, true}, 48000, 2);
    const auto waitCold = [&](const auto& predicate) {
        return hypha::tests::reference_control::waitUntil (
            std::chrono::steady_clock::now() + std::chrono::seconds (10),
            [&] { return predicate (cold.snapshot()); });
    };
    require (waitCold ([] (const auto& state) { return state.libraryReceived; }),
             "cold AU receives the local library with no editor");
    int editor = 0;
    cold.setEditorPresented (true, &editor, false);
    require (!cold.snapshot().checkReady && ref::revision_detail::pathChecksForTest.load() == probes,
             "unattached editor and the restored/default Check never probe source paths");
    cold.setEditorPresented (true, &editor, true);
    require (waitCold ([] (const auto& state) { return state.checkReady; })
        && ref::revision_detail::pathChecksForTest.load() > probes && !cold.snapshot().bSelected,
        "actual Reference surface verifies the file without auditioning");
    cold.setEditorPresented (false, &editor);
}
