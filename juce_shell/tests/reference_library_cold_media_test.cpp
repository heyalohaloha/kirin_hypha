// 外付けの音源への最初の自動の読みを、本物の Reference の画面まで保留する試験（reference_library_test.cpp から分けた）。
#include "ReferenceControllerTestAccess.h"
#include "reference_runtime_v2_analysis_test_support.h"
#include <functional>
#include <cstring>
#include "reference_rt_probe.h"
#include "../src/HyphaReferenceAction.h"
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
    // CI's slow macOS hosts can take more than 10 s for the first verification.
    const auto waitCold = [&](const auto& predicate, int seconds = 10) {
        return hypha::tests::reference_control::waitUntil (
            std::chrono::steady_clock::now() + std::chrono::seconds (seconds),
            [&] { return predicate (cold.snapshot()); });
    };
    require (waitCold ([] (const auto& state) { return state.libraryReceived; }),
             "cold AU receives the local library with no editor");
    const auto deferred = [] (const auto& view)
    {
        return view.checkSelection && view.checkSelection->initialSourceDeferred;
    };
    require (waitCold (deferred), "local Check identity is published without source audio");
    const auto coldView = cold.snapshot();
    require (coldView.libraryReceived && coldView.comparisonSlot == 2 && coldView.presetId.isNotEmpty()
        && !hypha::reference_ui::opensKirinOsPreset (coldView), "only the actual Hypha Reference view unlocks media");
    auto existingKirinOsWait = coldView;
    existingKirinOsWait.initialSourceDeferred = false;
    require (hypha::reference_ui::opensKirinOsPreset (existingKirinOsWait),
             "an ordinary Check wait keeps its existing Kirin OS recovery");

    auto saved = cold.savedSettings();
    const auto& identity = *coldView.checkSelection;
    saved.check = { identity.presetId, identity.checkId, identity.candidateId, identity.cueId };
    cold.restoreSettings (saved);
    const auto restored = cold.savedSettings().check;
    require (restored.target() == saved.check.target() && restored.cueId == saved.check.cueId,
             "a cold restore keeps the exact Check choice");
    int editor = 0;
    cold.setEditorPresented (true, &editor, false);
    require (!cold.snapshot().checkReady && ref::revision_detail::pathChecksForTest.load() == probes,
             "unattached editor and the restored/default Check never probe source paths");
    cold.setEditorPresented (true, &editor, true);
    const bool verified = waitCold ([&] (const auto& state) {
        // Without host audio there is no A capture or transport page, so the Check is verified but not buffered.
        return state.checkSelection && state.checkSelection->state == ref::RuntimeState::ready && !deferred (state)
            && ref::revision_detail::pathChecksForTest.load() > probes;
    }, 30);
    const auto opened = cold.snapshot();
    if (!verified)
    {
        const auto& check = opened.checkSelection;
        std::cerr << "cold Reference: ready=" << opened.checkReady << " deferred=" << deferred (opened)
                  << " pathChecks=" << ref::revision_detail::pathChecksForTest.load() - probes
                  << " state=" << (check ? static_cast<int> (check->state) : -1)
                  << " reason=" << (check ? check->rejectionCode : juce::String ("no check")) << '\n';
    }
    require (verified && !opened.bSelected, "actual Reference surface verifies the file without auditioning");
    cold.setEditorPresented (false, &editor);
}
