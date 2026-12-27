#include <cstdio>
#include "../src/signal/HostBuffer.h"
#include "../src/signal/ProductBlockMessage.h"
#include "../src/measure/LogicEditorAdmission.h"
#include <optional>
#include <utility>
#include <string_view>
namespace {
struct AdmissionProbePlan { bool active; constexpr bool usable() const { return active; } };
struct AdmissionProbe { unsigned generation, revision; bool automatic; std::optional<AdmissionProbePlan> signal; };
constexpr bool verifyEditorAdmissionProbe()
{
    const auto check = [](AdmissionProbe r, bool v, unsigned g, bool on, unsigned rev, bool ap, bool sp)
    {
        unsigned reads = 0;
        auto text = hypha::measure_face::editorRefusal (r, [&]{++reads; return v;}, [&]{++reads; return g;},
            [&]{++reads; return on;}, [&]{++reads; return rev;}, [&]{++reads; return ap;}, [&]{++reads; return sp;});
        return std::pair<std::string_view,unsigned>{text ? text : "", reads};
    };
    const AdmissionProbe automatic{1,2,true,std::nullopt}, signal{1,2,false,AdmissionProbePlan{true}};
    return check(automatic,false,9,false,9,false,false).first == "editor_hidden_or_blind"
        && check(automatic,false,9,false,9,false,false).second == 1
        && check({0,2,true,std::nullopt},true,1,true,2,true,false).first == "editor_no_generation"
        && check(automatic,true,9,true,2,true,false).first == "editor_generation_changed"
        && check(automatic,true,1,false,2,true,false).first == "editor_not_ready"
        && check(automatic,true,1,true,9,true,false).first == "editor_mode_changed"
        && check(automatic,true,1,true,2,false,false).first == "editor_page_or_plan_changed"
        && check({1,2,false,AdmissionProbePlan{false}},true,1,true,2,false,true).first == "editor_page_or_plan_changed"
        && check(signal,true,1,true,2,false,true).first.empty()
        && check(automatic,true,1,true,2,true,false).first.empty();
}
static_assert (verifyEditorAdmissionProbe());
}
#include "../src/EditorPresentationPoll.h"
static_assert (hypha::editor_presentation::intervalMs (true, 30) == 33);
static_assert (hypha::editor_presentation::intervalMs (false, 30) == 80);
static_assert (hypha::editor_presentation::intervalMs (true, 10) == 100);
static_assert (hypha::editor_presentation::intervalMs (false, 10) == 100);
static_assert (hypha::editor_presentation::intervalMs (false, 0) == 0);
#include "../src/HyphaMeasurePainter.h"
#include "MeasureCompactActionGeometryContract.h"
#include "../src/HyphaTimeFrameSource.h"
#include "../src/OutputOwnership.h"
#include "../src/HyphaMeasureLive.h"
#include "../src/HyphaDisplayNumber.h"
#include "../src/measure/MeasureLayout.h"
#include "../src/signal/ProductAutoRunIdentity.h"

#include "MeasurePressIdentityContract.h"
#include "../src/signal/ProductAdmissionDiag.h"
#include "../src/measure/MeasureReleaseHint.h"
#include <limits>
#include "../src/HyphaShortcutBindings.h"
#include "../src/HyphaSurfacePresentation.h"
#include "../src/HyphaPairLabels.h"
#include "MeasureSurfaceHeaderContract.h"
#include "StoppedRouteNoticeContract.h"
static_assert (std::string_view (hypha::pair_labels::choiceNotConfirmed (false)).find ("not confirmed") != std::string_view::npos);
static_assert (std::string_view (hypha::pair_labels::choiceNotConfirmed (true)).find ("changed") != std::string_view::npos);
static_assert (std::string_view (hypha::pair_labels::waitingForExact).find ("selected PRE") != std::string_view::npos);

using hypha::signal_product::signalMenuSelectionExpired;
static_assert (! signalMenuSelectionExpired (53, 53));
static_assert (signalMenuSelectionExpired (53, 54));
static_assert (signalMenuSelectionExpired (54, 53));
using hypha::time_presentation::FrameSource;
static_assert (FrameSource { 7, 19, 27 }.matches ({ 7, 19, 27 }));
static_assert (! FrameSource { 7, 19, 27 }.matches ({ 8, 19, 27 })); // project/pair or restore
static_assert (! FrameSource { 7, 19, 27 }.matches ({ 7, 20, 27 })); // new stream/format
static_assert (! FrameSource { 7, 19, 27 }.matches ({ 7, 19, 28 })); // analyzer rebuilt
using hypha::observatory::Domain;
using hypha::observatory::Role;
using hypha::measure_face::Mode;
using hypha::surface_presentation::measurementDomains;
using hypha::surface_presentation::measurementLabels;

static_assert (measurementDomains.size() == 5 && measurementLabels.size() == 5);
using hypha::signal_product::cubaseObservationBlock;
static_assert (std::string_view (cubaseObservationBlock (false, false, false)) == "BLOCKED CUBASE STOPPED TIMING");
static_assert (std::string_view (cubaseObservationBlock (true, false, false)) == "BLOCKED IDENTITY");
static_assert (std::string_view (cubaseObservationBlock (true, true, false)) == "BLOCKED CUBASE OBSERVATION CHANGED");
static_assert (std::string_view (cubaseObservationBlock (true, true, true)) == "BLOCKED CUBASE GEOMETRY ONLY");
using hypha::signal_product::admission_diag::belongsToAutoPress;
static_assert (belongsToAutoPress (19, 33, 33, true));
static_assert (! belongsToAutoPress (19, 33, 33, false));
static_assert (! belongsToAutoPress (19, 33, 34, true));
static_assert (! belongsToAutoPress (0, 33, 33, true));
static_assert (! belongsToAutoPress (19, 0, 0, true));
constexpr unsigned logicPressTestMask (std::uint64_t observed, bool known, bool output)
{
    hypha::signal_product::Status state {};
    state.generation = observed;
    state.started = 1;
    state.witnessTrip = hypha::signal_product::WitnessObservation::quiet;
    return hypha::signal_product::admission_diag::logicAutoStatusMask (19, 33, state, known, true, output);
}
static_assert (logicPressTestMask (33, true, false) == (1u | 2u | 32u));
static_assert (logicPressTestMask (33, true, true) == (1u | 2u));
static_assert (logicPressTestMask (34, true, false) == 0u);
static_assert (logicPressTestMask (33, false, false) == 0u);
using hypha::signal_product::admission_diag::LogicAttempt;
using hypha::signal_product::admission_diag::logicAttemptLabel;
static_assert (std::string_view (logicAttemptLabel (LogicAttempt::noGeneration)) == "no_control_generation");
static_assert (std::string_view (logicAttemptLabel (LogicAttempt::staleGeneration)) == "stale_control_generation");
static_assert (std::string_view (logicAttemptLabel (LogicAttempt::planMismatch)) == "plan_changed");
static_assert (std::string_view (logicAttemptLabel (LogicAttempt::nativeRejected)) == "native_control_rejected");
static_assert (std::string_view (logicAttemptLabel (LogicAttempt::nativeAccepted)) == "native_control_accepted");
static_assert (measurementDomains[3] == Domain::space && measurementDomains[4] == Domain::measure);
static_assert (std::string_view { measurementLabels[4] } == "MEASURE");
static_assert (! hypha::observatory::domainCapabilities (Role::pre).allows (Domain::measure));
static_assert (hypha::observatory::domainCapabilities (Role::post).allows (Domain::measure));
static_assert (hypha::measure_face::selectedMode (false, false) == Mode::automatic);
static_assert (hypha::measure_face::selectedMode (true, false) == Mode::sound);
static_assert (hypha::measure_face::selectedMode (false, true) == Mode::signal);
// Only a real output fence warns; a prepared plan, offline alone, or other owners do not.
namespace {
using namespace hypha::output_owner;
static_assert (signalExportHoldNotice (true, bit (State::signalMeasure)));
static_assert (signalExportHoldNotice (true, bit (State::signalMeasure) | bit (State::offline)));
static_assert (! signalExportHoldNotice (false, bit (State::signalMeasure)));
static_assert (! signalExportHoldNotice (true, bit (State::offline)));
static_assert (! signalExportHoldNotice (true, bit (State::audition)));
static_assert (! signalExportHoldNotice (true, 0));
}
#include "SoundNamingContract.h"
int main()
{
    const auto fail = [] (int code, int line) { std::fprintf (stderr, "Measure surface contract line %d failed (code %d)\n", line, code); return code; };
   #if JUCE_MAC
    const auto macProbe = hypha::signal_product::macLocalDeviceProbeLabel;
    if (! macProbe (1, "Studio One") || ! macProbe (1, "Studio Pro")
        || ! macProbe (2, "Studio One") || ! macProbe (2, "Studio Pro")
        || ! macProbe (2, "Cubase") || ! macProbe (2, "Cubase 16")
        || macProbe (1, "Cubase 16") || macProbe (2, "Cubase Scanner")) return fail (82, __LINE__);
   #endif
    {
        using namespace hypha::signal_product;
        for (const auto* name : { "Sonar", "SONAR", "Cakewalk", "Cakewalk Sonar" })
        {
            if (! sonarExecutableLabel (name)) return fail (95, __LINE__);
            if (windowsSonarDeviceBufferNotice (1u, name) || windowsSonarDeviceBufferNotice (3u, name)) return fail (96, __LINE__);
           #if JUCE_WINDOWS
            if (! windowsSonarDeviceBufferNotice (2u, name)) return fail (97, __LINE__);
            const auto* notice = stoppedCallbackNotice (2u, juce::String (name));
            if (! notice || std::string_view (notice) != "BLOCKED SONAR NO RECENT PROCESSING") return fail (98, __LINE__);
           #else
            if (windowsSonarDeviceBufferNotice (2u, name)) return fail (97, __LINE__);
           #endif
        }
        for (const auto* name : { "SonarQube", "Cakewalk Helper", "Sonar.exe", "C:\\Sonar", "" })
            if (sonarExecutableLabel (name) || windowsSonarDeviceBufferNotice (2u, name)) return fail (99, __LINE__);
    }
    using MeasuredLayout = hypha::measure_face::MeasureLayout;
    for (const auto* code : { "BLOCKED AAX NO RECENT PROCESSING", "BLOCKED AAX TRANSPORT UNCONFIRMED",
                              "BLOCKED AAX RECORDING OR BYPASS", "BLOCKED AAX PLAYBACK ENGINE",
                              "BLOCKED AAX MAC OUTPUT BUFFER" })
        if (! MeasuredLayout::preferObservedAaxBlock (code)
            || MeasuredLayout::blockText (code) == MeasuredLayout::blockText ("BLOCKED ADMISSION")) return fail (100, __LINE__);
    for (const auto* code : { "BLOCKED AAX OTHER", "BLOCKED AU RECORDING OR BYPASS",
                              "BLOCKED ADMISSION", "STOP", "" })
        if (MeasuredLayout::preferObservedAaxBlock (code)) return fail (101, __LINE__);
    if (MeasuredLayout::blockText ("BLOCKED AAX RECORDING OR BYPASS")
        != MeasuredLayout::blockText ("BLOCKED AU RECORDING OR BYPASS")) return fail (102, __LINE__);
    const auto missing = juce::String::fromUTF8 (u8"—");
    using hypha::display_number::fixed;
    if (fixed (-0.049, 1) != "0.0" || fixed (-0.051, 1) != juce::String::fromUTF8 (u8"−0.1")
        || fixed (-0.001, 2) != "0.00" || fixed (20.25, 1).startsWithChar ('+')
        || fixed (std::numeric_limits<double>::infinity(), 1) != missing
        || fixed (std::numeric_limits<double>::quiet_NaN(), 2) != missing)
        return fail (62, __LINE__);
    using hypha::measure_face::MeasureLayout;
    using hypha::measure_face::ReleaseObservation;
    using hypha::measure_face::releaseHint;
    static_assert (std::string_view { releaseHint (ReleaseObservation::offline) }.find ("DAW export") != std::string_view::npos);
    static_assert (std::string_view { releaseHint (ReleaseObservation::noRecentProcessing) }.find ("keep playback stopped") != std::string_view::npos);
    static_assert (std::string_view { releaseHint (ReleaseObservation::noRecentProcessing) }.find ("If an export window is open") != std::string_view::npos);
    static_assert (std::string_view { releaseHint (ReleaseObservation::offline) }.find ("If an export window is open") == std::string_view::npos);
    static_assert (std::string_view { releaseHint (ReleaseObservation::formatChanging) }.find ("sample rate and buffer") != std::string_view::npos);
    static_assert (std::string_view { releaseHint (ReleaseObservation::other) }.find ("not confirmed") != std::string_view::npos);
    constexpr std::string_view changed { releaseHint (ReleaseObservation::formatChanging) };
    static_assert (changed.find ("wait for quiet") != std::string_view::npos
                   && changed.find ("Output return is not confirmed") != std::string_view::npos);
    static_assert (changed != releaseHint (ReleaseObservation::offline)
                   && changed != releaseHint (ReleaseObservation::noRecentProcessing));
    if (juce::String (MeasureLayout::stopCodeForPair (false)) != "STOP"
        || ! MeasureLayout::blockText (MeasureLayout::stopCodeForPair (true)).contains ("Confirm normal output")
        || MeasureLayout::blockText (MeasureLayout::stopCodeForPair (true)) == MeasureLayout::blockText ("BLOCKED PAIR"))
        return fail (46, __LINE__);
    if (! MeasureLayout::blockText ("BLOCKED AAX PLAYBACK ENGINE").contains ("H/W Buffer Size")
        || MeasureLayout::blockText ("BLOCKED AAX PLAYBACK ENGINE") == MeasureLayout::blockText ("BLOCKED BUFFER")) return fail (14, __LINE__);
    for (const auto* reason : {"BLOCKED AAX PLAYBACK ENGINE","BLOCKED AAX MAC OUTPUT BUFFER",
         "BLOCKED AAX NO RECENT PROCESSING","BLOCKED REAPER AU DEVICE SOURCE","BLOCKED BUFFER SOURCE",
         "BLOCKED SONAR DEVICE BUFFER","BLOCKED CUBASE DEVICE BUFFER",
         "BLOCKED CUBASE GEOMETRY ONLY"})
        if (! soundNamedOnlyWhereAllowed() || MeasureLayout::blockText (reason).containsIgnoreCase ("SOUND")
            || MeasureLayout::compactBlockText (reason).containsIgnoreCase ("SOUND")
            || MeasureLayout::autoInventoryBlockText (reason).containsIgnoreCase ("SOUND")) return fail (121, __LINE__);
    const auto winPlayback = MeasureLayout::blockText ("BLOCKED AAX PLAYBACK ENGINE");
    const auto aaxCallback = MeasureLayout::blockText ("BLOCKED AAX NO RECENT PROCESSING");
    if (! winPlayback.contains ("Playback Engine") || ! winPlayback.contains ("leave playback stopped")
        || ! aaxCallback.contains ("Turn off Dynamic Plugin Processing") || ! aaxCallback.contains ("not sending stopped audio")
        || aaxCallback.contains ("frozen")
        || winPlayback.contains ("Dynamic Plugin Processing")
        || MeasureLayout::blockText ("BLOCKED AAX MAC OUTPUT BUFFER").contains ("Dynamic Plugin Processing")
        || aaxCallback.contains ("on Windows")) return fail (82, __LINE__);
    const auto macOutput = MeasureLayout::blockText ("BLOCKED AAX MAC OUTPUT BUFFER");
    const auto toolsLabel = hypha::signal_product::proToolsAaxHostLabel;
    if (! toolsLabel (3, "Pro Tools") || ! toolsLabel (3, "ProTools")
        || ! toolsLabel (3, "Pro Tools Developer") || ! toolsLabel (3, "PRO TOOLS DEVELOPER")
        || toolsLabel (1, "Pro Tools Developer") || toolsLabel (2, "Pro Tools Developer")
        || toolsLabel (3, "Pro Tools Developer Helper") || toolsLabel (3, "Pro Tools Developer.exe")
        || toolsLabel (3, "")) return fail (107, __LINE__);
    if (! macOutput.contains ("Playback Engine") || ! macOutput.contains ("output device")
        || macOutput == MeasureLayout::blockText ("BLOCKED AAX PLAYBACK ENGINE")) return fail (60, __LINE__);
    const auto sonar = MeasureLayout::blockText ("BLOCKED SONAR DEVICE BUFFER");
    if (! sonar.contains ("I/O buffer is unverified") || ! sonar.contains ("Audio > Driver Settings")
        || ! sonar.contains ("Keep playback stopped") || sonar.contains ("Always Stream Audio Through FX")
        || sonar == MeasureLayout::blockText ("BLOCKED SONAR NO RECENT PROCESSING")
        || sonar == MeasureLayout::blockText ("BLOCKED BUFFER SOURCE")) return fail (61, __LINE__);
    if (! MeasureLayout::blockText ("BLOCKED BUFFER SOURCE").contains ("Open the DAW audio settings")
        || ! MeasureLayout::blockText ("BLOCKED CUBASE GEOMETRY ONLY").contains ("Stopped blocks received")
        || ! MeasureLayout::blockText ("BLOCKED CUBASE GEOMETRY ONLY").contains ("Block size is not the device buffer")
        || MeasureLayout::blockText ("BLOCKED BUFFER SOURCE") == MeasureLayout::blockText ("BLOCKED BUFFER")) return fail (15, __LINE__);
    const auto cubaseWaiting = MeasureLayout::blockText ("BLOCKED CUBASE STOPPED TIMING");
    if (! cubaseWaiting.contains ("timing is not confirmed") || ! cubaseWaiting.contains ("If Audio Mixdown")
        || cubaseWaiting == MeasureLayout::blockText ("BLOCKED CUBASE GEOMETRY ONLY")
        || cubaseWaiting == MeasureLayout::blockText ("BLOCKED BUFFER")) return fail (65, __LINE__);
    const auto cubaseBuffer = MeasureLayout::blockText ("BLOCKED CUBASE DEVICE BUFFER");
    const auto cubaseShort = MeasureLayout::compactBlockText ("BLOCKED CUBASE NO RECENT PROCESSING");
    const auto cubaseFull = MeasureLayout::blockText ("BLOCKED CUBASE NO RECENT PROCESSING");
    if (cubaseShort.length() >= cubaseFull.length() || ! cubaseShort.contains ("Turn on track Monitor")
        || ! cubaseFull.contains ("Turn on Monitor on this track")
        || ! MeasureLayout::compactBlockText ("BLOCKED CUBASE STOPPED TIMING").contains ("check PRE and POST")
        || ! MeasureLayout::compactBlockText ("BLOCKED CUBASE DEVICE BUFFER").contains ("Check Studio Setup")
        || MeasureLayout::compactBlockText ("BLOCKED CUBASE STOPPED TIMING").length() >= cubaseWaiting.length()
        || MeasureLayout::compactBlockText ("BLOCKED CUBASE DEVICE BUFFER").length() >= cubaseBuffer.length()) return fail (106, __LINE__);
    using hypha::signal_product::cubaseVst3DeviceBufferNotice;
    if (! stoppedRouteWordsHold()) return fail (107, __LINE__);
    if (! cubaseVst3DeviceBufferNotice (2, "Cubase 16")
        || ! cubaseVst3DeviceBufferNotice (2, "Cubase15.exe")
        || ! cubaseVst3DeviceBufferNotice (2, "Cubase")
        || cubaseVst3DeviceBufferNotice (2, "Cubase Scanner 16")
        || ! cubaseVst3DeviceBufferNotice (2, "Cubase 16.0.EXE")
        || cubaseVst3DeviceBufferNotice (2, "Cubase16..0")
        || cubaseVst3DeviceBufferNotice (2, "Cubase16.")
        || cubaseVst3DeviceBufferNotice (2, "Cubase.16")
        || cubaseVst3DeviceBufferNotice (2, "Cubase.")
        || cubaseVst3DeviceBufferNotice (1, "Cubase")
        || cubaseVst3DeviceBufferNotice (2, nullptr)
        || cubaseWaiting.contains ("Suspend VST 3 Plug-in Processing")
        || ! cubaseWaiting.contains ("current PRE and POST")
        || ! MeasureLayout::blockText ("BLOCKED CUBASE NO RECENT PROCESSING").contains ("Settings > Plug-ins > Advanced")
        || ! MeasureLayout::blockText ("BLOCKED CUBASE NO RECENT PROCESSING").contains ("if enabled")
        || ! MeasureLayout::blockText ("BLOCKED CUBASE NO RECENT PROCESSING").contains ("Suspend VST 3 Plug-in Processing When no Audio Signals are Received")
        || MeasureLayout::blockText ("BLOCKED CUBASE GEOMETRY ONLY").contains ("Suspend VST 3 Plug-in Processing")
        || ! cubaseBuffer.contains ("Studio Setup") || ! cubaseBuffer.contains ("Leave playback stopped")
        || cubaseBuffer == cubaseWaiting
        || cubaseBuffer == MeasureLayout::blockText ("BLOCKED CUBASE GEOMETRY ONLY")) return fail (83, __LINE__);
    static_assert (hypha::signal_product::matchingNominalRates (48000, 48000, 48000));
    static_assert (! hypha::signal_product::matchingNominalRates (48000, 48000, 44100));
    static_assert (! hypha::signal_product::matchingNominalRates (0, 0, 0));
    using hypha::signal_product::currentMacBufferCandidate;
    using hypha::signal_product::sonarDeviceBufferNotice;
    if (! currentMacBufferCandidate ({256, 91, 4, 100}, 4, 250'000'100)
        || currentMacBufferCandidate ({256, 91, 4, 100}, 4, 250'000'101)
        || currentMacBufferCandidate ({256, 91, 4, 100}, 5, 101)
        || currentMacBufferCandidate ({256, 0, 4, 100}, 4, 101)
        || currentMacBufferCandidate ({256, 91, 4, 100}, 4, 99)
        || currentMacBufferCandidate ({4097, 91, 4, 100}, 4, 101)
        || ! sonarDeviceBufferNotice (2, "Cakewalk.EXE") || ! sonarDeviceBufferNotice (2, "sonar.exe")
        || ! sonarDeviceBufferNotice (2, "SONAR.EXE")
        || sonarDeviceBufferNotice (2, "SonarQube.exe") || sonarDeviceBufferNotice (2, "Cakewalk.exe.helper")
        || sonarDeviceBufferNotice (1, "Sonar") || sonarDeviceBufferNotice (2, "Cakewalk Scanner.exe")
        || sonarDeviceBufferNotice (2, nullptr)
        || MeasureLayout::blockText ("BLOCKED STUDIO PRO DEVICE BUFFER HAL ONLY")
            == MeasureLayout::blockText ("BLOCKED STUDIO PRO DEVICE BUFFER")) return fail (96, __LINE__);
    const auto studioBuffer = MeasureLayout::blockText ("BLOCKED STUDIO PRO DEVICE BUFFER");
    if (! studioBuffer.contains ("Studio One") || ! studioBuffer.contains ("Device Block Size")
        || ! studioBuffer.contains ("Device Buffer Size") || ! studioBuffer.contains ("Audio Setup")
        || ! studioBuffer.contains ("not Dropout Protection") || ! studioBuffer.contains ("Keep playback stopped")
        || studioBuffer == MeasureLayout::blockText ("BLOCKED BUFFER SOURCE")) return fail (59, __LINE__);
    using hypha::signal_product::studioDeviceBufferNotice;
    if (! studioDeviceBufferNotice (2, "Studio Pro") || ! studioDeviceBufferNotice (2, "Studio One")
        || ! studioDeviceBufferNotice (2, "Studio Pro.exe") || ! studioDeviceBufferNotice (2, "STUDIO ONE.EXE")
        || studioDeviceBufferNotice (2, "Studio One Scanner") || studioDeviceBufferNotice (2, "Other Studio Pro.exe")
        || studioDeviceBufferNotice (2, nullptr) || studioDeviceBufferNotice (3, "Studio Pro")) return fail (63, __LINE__);
   #if JUCE_MAC
    // Named in-process AU diagnoses are recognized on Mac, not other wrappers
    // or the AU helper. This test never qualifies the host for output.
    if (! studioDeviceBufferNotice (1, "Studio Pro") || ! studioDeviceBufferNotice (1, "Studio One")
        || studioDeviceBufferNotice (1, "Studio Pro Scanner")
        || studioDeviceBufferNotice (1, "AUHostingService")) return fail (63, __LINE__);
   #else
    if (studioDeviceBufferNotice (1, "Studio Pro") || studioDeviceBufferNotice (1, "Studio One")) return fail (63, __LINE__);
   #endif
    if (! MeasureLayout::blockText ("BLOCKED AAX NO RECENT PROCESSING").contains ("not sending stopped audio")
        || ! MeasureLayout::blockText ("BLOCKED AAX NO RECENT PROCESSING").contains ("Dynamic Plugin Processing")
        || MeasureLayout::blockText ("BLOCKED AAX NO RECENT PROCESSING") == MeasureLayout::blockText ("BLOCKED AAX PLAYBACK ENGINE")
        || MeasureLayout::blockText ("BLOCKED AAX NO RECENT PROCESSING") == MeasureLayout::blockText ("BLOCKED AU NO CALLBACK")) return fail (16, __LINE__);
    const auto aaxUnknownTransport = MeasureLayout::blockText (hypha::signal_product::aaxStoppedTransportBlock);
    if (! aaxUnknownTransport.contains ("not recording") || ! aaxUnknownTransport.contains ("empty measurement track")
        || aaxUnknownTransport == MeasureLayout::blockText ("BLOCKED AAX NO RECENT PROCESSING")
        || aaxUnknownTransport == MeasureLayout::blockText ("BLOCKED AAX PLAYBACK ENGINE")) return fail (94, __LINE__);
    using hypha::signal_product::showLogicNonQuietOffer;
    static_assert (showLogicNonQuietOffer (true, true, false, false));
    static_assert (! showLogicNonQuietOffer (true, false, false, false));
    static_assert (! showLogicNonQuietOffer (false, true, false, false));
    static_assert (! showLogicNonQuietOffer (true, true, true, false));
    static_assert (! showLogicNonQuietOffer (true, true, false, true));
    const auto logicStopped = MeasureLayout::blockText (hypha::signal_product::logicStoppedRouteBlock);
    if (! logicStopped.contains ("software instrument") || ! logicStopped.contains ("PRE then POST")
        || ! logicStopped.contains ("wait for Start") || logicStopped.contains ("Record")
        || ! MeasureLayout::blockText (hypha::signal_product::logicNonQuietBlock).contains ("stop MIDI")) return fail (88, __LINE__);
    using hypha::signal_product::nativePreparationBlock;
    if (! MeasureLayout::blockText (nativePreparationBlock ("PAIR_DUPLICATE_POST", true)).contains ("Two POST")
        || ! MeasureLayout::blockText (nativePreparationBlock ("PAIR_DUPLICATE_PRE", true)).contains ("Two PRE")
        || std::strcmp (nativePreparationBlock ("PAIR_MISSING_OR_BUSY", true), "BLOCKED LOGIC PRE") != 0)
        return fail (117, __LINE__);
    using hypha::signal_product::attributedLogicAu;
    const juce::uint64 validLogicHost = (juce::uint64 (1) << 32) | 0x00120400u;
    if (! attributedLogicAu ("Logic Pro", 0)
        || ! attributedLogicAu ("AUHostingServiceXPC", validLogicHost)
        || attributedLogicAu ("AUHostingServiceXPC", 0)
        || attributedLogicAu ("AUHostingServiceXPC", validLogicHost | (juce::uint64 (1) << 63))
        || attributedLogicAu ("REAPER", validLogicHost)
        || attributedLogicAu ("Logic Pro Scanner", validLogicHost)
        || logicStopped == MeasureLayout::blockText ("BLOCKED AU NO CALLBACK")) return fail (89, __LINE__);
    constexpr auto identity = "BLOCKED AU HOST IDENTITY", logicCallback = "BLOCKED AU LOGIC STOPPED CALLBACK";
    if (! MeasureLayout::compactBlockText (identity).contains ("DAW identity")
        || ! MeasureLayout::compactBlockText (logicCallback).containsIgnoreCase ("empty instrument track")
        || MeasureLayout::autoInventoryBlockText (identity) != "Check the AU plug-in"
        || MeasureLayout::autoInventoryBlockText (logicCallback) != "Check empty instrument track")
        return fail (121, __LINE__);
    if (! logicStopped.contains ("not Stereo Out") || ! logicStopped.contains ("PRE then POST enabled")
        || ! logicStopped.contains ("Leave playback stopped"))
        return fail (122, __LINE__);
    using hypha::signal_product::displayCompletedSignalWhilePlayback;
    static_assert (displayCompletedSignalWhilePlayback (2, true, false, "BLOCKED PLAYING"));
    static_assert (displayCompletedSignalWhilePlayback (2, true, false, "BLOCKED AU LOGIC PLAYING"));
    static_assert (!displayCompletedSignalWhilePlayback (2, true, true, "BLOCKED PLAYING"));
    static_assert (!displayCompletedSignalWhilePlayback (2, false, false, "BLOCKED PLAYING"));
    static_assert (!displayCompletedSignalWhilePlayback (2, true, false, "BLOCKED NATIVE FORMAT CHANGED"));
    static_assert (!displayCompletedSignalWhilePlayback (2, true, false, "BLOCKED PAIR"));
    static_assert (!displayCompletedSignalWhilePlayback (0, true, false, "BLOCKED PLAYING") && !displayCompletedSignalWhilePlayback (1, true, false, "BLOCKED PLAYING"));
    const juce::String busy ("BLOCKED OTHER MEASUREMENT"), waitText ("Wait for the other measurement to finish");
    if (MeasureLayout::blockText (busy) != waitText || MeasureLayout::compactBlockText (busy) != waitText
        || MeasureLayout::autoInventoryBlockText (busy) != waitText) return fail (145, __LINE__);
    const juce::String previousRun ("Measured original result");
    if (MeasureLayout::nextRequestStatus (previousRun, false, false, "BLOCKED AU NO CALLBACK") != "BLOCKED AU NO CALLBACK"
        || MeasureLayout::nextRequestStatus (previousRun, true, false, "BLOCKED AU NO CALLBACK") != "TAIL ACTIVE"
        || MeasureLayout::nextRequestStatus (previousRun, false, true, "BLOCKED AU NO CALLBACK") != previousRun
        || ! juce::String (MeasureLayout::acceptedRequest()).contains ("Waiting for PRE and POST")
        || juce::String (MeasureLayout::acceptedRequest()).contains ("measured")) return fail (66, __LINE__);
    using hypha::signal_product::stoppedCallbackNotice;
    const auto noRecent = [&] (unsigned format, const char* name)
    {
        const auto* reason = stoppedCallbackNotice (format, name);
        return reason ? MeasureLayout::blockText (reason) : juce::String {};
    };
    if (noRecent (3, "Pro Tools Developer") != noRecent (3, "Pro Tools")
        || noRecent (3, "Pro Tools Developer").isEmpty()
        || noRecent (2, "Pro Tools Developer").isNotEmpty()
        || noRecent (3, "Pro Tools Developer Helper").isNotEmpty()) return fail (120, __LINE__);
    if (! noRecent (1, "REAPER").contains ("Run FX when stopped")
        || ! noRecent (2, "REAPER").contains ("Run FX when stopped")
        || noRecent (1, "reaper64.exe").isNotEmpty()
        || noRecent (2, "reaper64.exe.helper").isNotEmpty()
        || ! noRecent (2, "Cubase16").contains ("Suspend VST 3")
        || ! noRecent (2, "Cubase16.exe").contains ("Suspend VST 3")
        || ! noRecent (2, "Cubase 16.0.EXE").contains ("Suspend VST 3")
        || noRecent (2, "Cubase 16 Scanner.exe").isNotEmpty()
        || noRecent (1, "Cubase16.exe").isNotEmpty()
        || ! noRecent (2, "Studio Pro").contains ("standard monitoring")
        || ! noRecent (2, "Sonar").contains ("Always Stream Audio Through FX")
        || ! noRecent (2, "Cakewalk").contains ("Sonar/Cakewalk")
        || ! noRecent (3, "ProTools").contains ("Turn off Dynamic Plugin Processing")
        || noRecent (2, "Cubase Scanner 16").isNotEmpty() || noRecent (2, "Pro Tools").isNotEmpty()
        || noRecent (1, "Logic Pro").isNotEmpty()) return fail (91, __LINE__);
   #if JUCE_WINDOWS
    if (! noRecent (2, "reaper64.exe").contains ("Run FX when stopped") || noRecent (1, "Studio Pro").isNotEmpty()) return fail (91, __LINE__);
   #elif JUCE_MAC
    if (noRecent (2, "reaper64.exe").isNotEmpty() || ! noRecent (1, "Studio Pro").contains ("standard monitoring")
        || noRecent (1, "Studio One Scanner").isNotEmpty()) return fail (91, __LINE__);
   #endif
    using hypha::signal_product::nativePreparationBlock;
    const auto unavailable = [] (unsigned wrapper, const char* app, const char* reason) {
        return juce::String (nativePreparationBlock (reason, false, wrapper, app)) == "BLOCKED REAPER FAMILY";
    };
   #if JUCE_WINDOWS
    constexpr bool windowsAlias = true;
   #else
    constexpr bool windowsAlias = false;
   #endif
    if (! unavailable (1, "REAPER", "FAMILY") || ! unavailable (2, "reaper", "FAMILY")
        || unavailable (1, "REAPER Scanner", "FAMILY") || unavailable (2, nullptr, "FAMILY")
        || unavailable (2, "REAPER", nullptr) || unavailable (2, "REAPER", "FORMAT")
        || unavailable (3, "REAPER", "FAMILY")
        || unavailable (2, "reaper64.exe", "FAMILY") != windowsAlias) return fail (124, __LINE__);
    for (const auto* code : {"BLOCKED REAPER FAMILY", "BLOCKED REAPER DEVICE BUFFER"})
    {
        const auto full = MeasureLayout::blockText (code);
        const auto brief = MeasureLayout::compactBlockText (code);
        const auto strip = MeasureLayout::autoInventoryBlockText (code);
        const bool family = juce::String (code) == "BLOCKED REAPER FAMILY", familyOk = full.contains ("not confirmed") && full.contains ("same plug-in format") && full.contains ("Pause playback and recording") && strip.contains ("PRE and POST formats");
        if (full.contains ("SOUND") || full.startsWith ("BLOCKED") || ! brief.containsChar ('\n') || brief == full || strip.containsChar ('\n') || strip.isEmpty()
            || (family ? ! familyOk : (! full.contains ("render block size is not the device buffer") || ! strip.contains ("Audio > Device")))) return fail (123, __LINE__);
    }
    const auto reaperBuffer = MeasureLayout::blockText ("BLOCKED REAPER DEVICE BUFFER");
    if (! reaperBuffer.contains ("if open") || ! reaperBuffer.containsIgnoreCase ("keep playback stopped")
        || ! reaperBuffer.contains ("render block size is not the device buffer")
        || reaperBuffer == MeasureLayout::blockText ("BLOCKED BUFFER SOURCE")
        || reaperBuffer == MeasureLayout::blockText ("BLOCKED REAPER AU DEVICE SOURCE")) return fail (58, __LINE__);
    using hypha::signal_product::reaperAuDeviceBufferNotice;
    const auto reaperAu = MeasureLayout::blockText ("BLOCKED REAPER AU DEVICE SOURCE");
    if (! reaperAuDeviceBufferNotice (1, "REAPER") || ! reaperAuDeviceBufferNotice (1, "Reaper")
        || reaperAuDeviceBufferNotice (2, "REAPER") || reaperAuDeviceBufferNotice (1, "REAPER Scanner")
        || reaperAuDeviceBufferNotice (1, "AUHostingServiceXPC") || reaperAuDeviceBufferNotice (1, nullptr)
        || ! reaperAu.contains ("Audio > Device") || ! reaperAu.contains ("Leave playback stopped")
        || reaperAu == reaperBuffer || reaperAu == MeasureLayout::blockText ("BLOCKED BUFFER")) return fail (64, __LINE__);
    constexpr auto choose = std::string_view { MeasureLayout::signalPlanNextStep (false, false) };
    constexpr auto wait = std::string_view { MeasureLayout::signalPlanNextStep (true, false) };
    static_assert (choose.find ("Choose a SIGNAL plan") != std::string_view::npos);
    static_assert (wait.find ("Wait for Start") != std::string_view::npos);
    static_assert (std::string_view { MeasureLayout::signalPlanNextStep (false, true) } != choose);
    static_assert (std::string_view { MeasureLayout::signalPlanNextStep (true, true) } != wait);
    KirinObservatoryFrame frame {};
    frame.version = KIRIN_OBSERVATORY_FRAME_VERSION;
    frame.meter.channels = 2;
    frame.meter.observed_frames = 48000;
    frame.meter.lufs_m = -15;
    KirinMeasureSoundView sound {};
    sound.count = 1;
    sound.points[0] = { 0.1, -20., -16., 4. };
    const auto read = [&] (unsigned state, int pair = KIRIN_PAIR_STATUS_PAIRED, bool isolated = false) {
        return hypha::measure_face::live (&frame, isolated, pair, state, sound);
    };
    constexpr auto ready = KIRIN_MEASURE_SOUND_READY;
    if (read (ready).local || read (ready).paired) return fail (2, __LINE__);
    frame.signal_state = KIRIN_SIGNAL_STATE_ACTIVE;
    frame.meter.state = KIRIN_METER_SESSION_ACTIVE;
    if (! read (ready).paired || read (ready, KIRIN_PAIR_STATUS_WAITING).paired) return fail (3, __LINE__);
    const auto goodSound = sound;
    const auto incomplete = [&] {
        const auto result = read (ready);
        return result.local && ! result.paired && std::string_view (result.hint).find ("Incomplete paired reading") == 0;
    };
    sound.count = 0;
    if (! incomplete()) return fail (101, __LINE__);
    sound.count = KIRIN_MEASURE_SOUND_POINTS + 1;
    if (! incomplete()) return fail (102, __LINE__);
    sound = goodSound;
    sound.points[0].post_lufs_m = std::numeric_limits<double>::quiet_NaN();
    if (! incomplete()) return fail (103, __LINE__);
    sound = goodSound;
    if (! read (ready).paired) return fail (104, __LINE__);
    const auto solo = read (KIRIN_MEASURE_SOUND_NO_PAIR, KIRIN_PAIR_STATUS_UNPAIRED);
    if (! solo.local || solo.paired || ! *solo.hint) return fail (4, __LINE__);
    if (read (ready, KIRIN_PAIR_STATUS_PAIRED, true).local) return fail (5, __LINE__);
    if (read (KIRIN_MEASURE_SOUND_NO_ALIGNED_LOUDNESS).paired) return fail (6, __LINE__);
    const auto aligning = hypha::measure_face::live (&frame, false, KIRIN_PAIR_STATUS_PAIRED,
        KIRIN_MEASURE_SOUND_NO_ALIGNED_LOUDNESS, sound, true);
    if (! aligning.local || aligning.paired
        || std::string_view (aligning.hint) != "Waiting for the same 400 ms through PRE and POST.") return fail (25, __LINE__);
    frame.comparison_reason = KIRIN_COMPARISON_REASON_JOIN_STALLED;
    const auto wrongPath = hypha::measure_face::live (&frame, false, KIRIN_PAIR_STATUS_PAIRED,
        KIRIN_MEASURE_SOUND_NO_ALIGNED_LOUDNESS, sound, true);
    if (! wrongPath.local || wrongPath.paired
        || std::string_view (wrongPath.hint) != "SOUND: no common 400 ms. Check PRE and POST on the same signal path.") return fail (26, __LINE__);
    frame.comparison_reason = 0;
    const auto cycle = hypha::measure_face::live (&frame, false, KIRIN_PAIR_STATUS_PAIRED,
        KIRIN_MEASURE_SOUND_NO_ALIGNED_LOUDNESS, sound, true, true, true);
    if (! cycle.local || cycle.paired
        || std::string_view (cycle.hint) != "SOUND needs 0.4 s of matching audio. Try one pass without Cycle") return fail (12, __LINE__);
    if (! hypha::measure_face::live (&frame, false, KIRIN_PAIR_STATUS_PAIRED,
                                    ready, sound, true, true, true).paired) return fail (13, __LINE__);
    frame.meter_stalled = 1;
    if (read (ready).paired || read (ready).local) return fail (7, __LINE__);
    frame.meter_stalled = 0;
    frame.meter.channels = 1;
    if (read (ready).paired || ! read (ready).local) return fail (8, __LINE__);
    frame.meter.channels = 2;
    sound.count = KIRIN_MEASURE_SOUND_POINTS + 1;
    if (read (ready).paired) return fail (9, __LINE__);
    frame.meter.lufs_m = std::numeric_limits<double>::quiet_NaN();
    if (read (ready).local) return fail (10, __LINE__);
    if (! hypha::measure_face::compact_action_test::noWidthCliff()) return fail (11, __LINE__);
    using namespace hypha::shortcuts;
    for (const auto& binding : table::bindings)
        if (binding.command == Command::showMeasure)
            return binding.key == '5' && ! binding.shift && binding.postOnly ? 0 : fail (1, __LINE__);
    return fail (1, __LINE__);
}
