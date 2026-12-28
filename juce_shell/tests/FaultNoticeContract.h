#pragma once

#include "../src/HyphaFeedbackStrip.h"
#include "../src/HyphaFaultSources.h"
#include "../src/HyphaReferenceFault.h"
#include "../src/HyphaMeasureLocalFile.h"
#include "../src/app_compare/PostHelperAliveWatch.h"
#include "../src/signal/MeasureAdmissionFeedback.h"
#include "../src/signal/ProductBuildMismatchNotice.h"
#include "TestTemporaryDirectory.h"
#include "FaultNoticeChecks.h"

namespace hypha::tests::fault_cases
{
using fault::Id;
using fault::Notices;

inline void verifyPaint (Id id, int width = 300)
{
    const auto* entry = fault::find (id);
    KIRIN_REQUIRE (entry != nullptr);
    for (auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        i18n::ScopedLanguage scope (language);
        FeedbackStrip strip;
        const int height = width * 2 / 3;
        strip.setPresentationContext (presentation::forEditor (width, height));
        strip.presentFault (id);
        if (id >= Id::appStart && id <= Id::appAudio) strip.offerRecovery ("APP");
        if (id == Id::allStop || id == Id::attach) strip.offerRecovery (i18n::tr ("MENU"));
        if (width >= 375 && (id == Id::link || (id >= Id::source && id <= Id::library)))
            strip.offerRecovery (width >= 450 ? i18n::tr ("OPEN REFERENCE") : juce::String ("Kirin OS"));
        const auto words = fault::copy (id);
        strip.setFeedback (words.full());
        strip.setBounds (strip.boundsFor ({ 0, height - 20, width, 20 }));
        KIRIN_REQUIRE (strip.getY() >= 0 && strip.getBottom() == height);
        const auto* close = strip.findChildWithID ("feedback-close-fault");
        const auto* recover = strip.findChildWithID ("feedback-recovery");
        KIRIN_REQUIRE (close && close->isVisible() && recover);
        if (recover->isVisible())
            KIRIN_REQUIRE (! recover->getBounds().intersects (close->getBounds()));
        // The code never runs under a button, and no button leaves the card.
        const auto& buttons = recover->isVisible() ? *recover : *close;
        KIRIN_REQUIRE (strip.getLocalBounds().contains (close->getBounds()));
        KIRIN_REQUIRE (! recover->isVisible() || strip.getLocalBounds().contains (recover->getBounds()));
        const fault::Layout layout (id, presentation::forEditor (width, height), width - 12);
        const bool beside = buttons.getX() > width / 2; // the wide card has its buttons at the right
        // Between them, and at 600 with the longest button name, the buttons keep a row of their own.
        const bool longName = recover->isVisible() && recover->getWidth() >= 200;
        KIRIN_REQUIRE (beside ? width >= 560 : width < (longName ? 900 : 600));
        KIRIN_REQUIRE (beside || text_style::shownWidth (layout.legend, words.code) <= width - 6 - buttons.getRight() - 4);
        text_style::ShownTextLog log;
        log.enableNativeMetrics();
        const auto image = strip.createComponentSnapshot (strip.getLocalBounds());
        KIRIN_REQUIRE (image.isValid());
        if (language == i18n::Language::japanese) KIRIN_REQUIRE (! log.nativeMetrics().empty());
        for (const auto& row : log.nativeMetrics())
        {
            const auto room = row.area.getIntersection (row.clip);
            if (row.required > room.getWidth() || row.sentWidth > room.getWidth() || row.requested != row.sentToPaint)
                std::cerr << "fault card: " << entry->code << " width=" << width << " language=" << static_cast<int> (language)
                          << " needs=" << row.required << " sent=" << row.sentWidth << " room=" << room.toString()
                          << " text=" << row.requested << std::endl;
            KIRIN_REQUIRE (row.requested == row.sentToPaint);
            KIRIN_REQUIRE (row.required <= room.getWidth() && row.sentWidth <= room.getWidth());
            // A wrapped row at y=51.4 leaves 51.4f + 14 - 51.4f, a hair under 14.
            KIRIN_REQUIRE (room.getHeight() + 0.01f >= row.height);
        }
        const auto shown = log.texts().joinIntoString ("").removeCharacters (" \r\n");
        const auto expected = i18n::tr (entry->event) + i18n::tr (entry->impact)
            + i18n::tr (entry->action) + i18n::tr ("Code %1").replace ("%1", entry->code);
        KIRIN_REQUIRE (shown.contains (expected.removeCharacters (" \r\n")));
        KIRIN_REQUIRE (strip.getTitle() == words.full());
        for (int i = 0; i < log.texts().size(); ++i)
        {
            if (beside && log.areas()[static_cast<size_t> (i)].getX() < static_cast<float> (width) / 2.0f)
                KIRIN_REQUIRE (log.areas()[static_cast<size_t> (i)].getRight() <= static_cast<float> (buttons.getX()));
            KIRIN_REQUIRE (! log.hasOverwideLine (log.texts()[i]));
            KIRIN_REQUIRE (strip.getLocalBounds().toFloat().contains (log.areas()[static_cast<size_t> (i)]));
        }
    }
}

// A page that tells its failure over the same button is not told again by a card.
inline void pageTellsItself()
{
    using Source = Notices::Source;
    FeedbackStrip strip;
    const auto* recover = dynamic_cast<observatory::Button*> (strip.findChildWithID ("feedback-recovery"));
    KIRIN_REQUIRE (recover != nullptr && recover->isPrimary());
    const auto expect = [&] (Id id, const juce::String& action, bool page)
    {
        juce::String text ("previous");
        const auto card = strip.present (id, action, text);
        KIRIN_REQUIRE (card == (page ? Id::none : id) && strip.faultShown() == card && strip.faultReported() == id);
        KIRIN_REQUIRE (text == (page ? fault::copy (id).code : fault::copy (id).full()));
        KIRIN_REQUIRE (recover->isVisible() == (! page && action.isNotEmpty()));
    };
    for (const auto id : { Id::appStart, Id::appTimeout, Id::appExit, Id::appAudio })
    { strip.faults.observe (Source::app, id); expect (id, "APP", true); expect (id, {}, false); }
    strip.faults.observe (Source::app, Id::none);
    for (const auto id : { Id::link, Id::source, Id::cache, Id::recordMismatch, Id::schema, Id::unknownSource, Id::library })
    { strip.faults.observe (Source::reference, id); expect (id, "Kirin OS", true); expect (id, {}, false); }
    // The page still shows C's own trouble; the request its button sent did not get out. That is said in full.
    strip.faults.observe (Source::reference, Id::source);
    strip.faults.report (Id::link, 1.);
    expect (Id::link, "Kirin OS", false);
    strip.faults.observe (Source::reference, Id::link);
    expect (Id::link, "Kirin OS", false);
    strip.faults.resolved (Id::link);
    expect (Id::link, "Kirin OS", true);
    expect (Id::write, i18n::tr ("SAVE AGAIN"), false);
    expect (Id::attach, i18n::tr ("MENU"), false);
    juce::String text ("Capture saved");
    KIRIN_REQUIRE (strip.present (Id::none, {}, text) == Id::none && text == "Capture saved" && strip.faultReported() == Id::none);
    // SAVE AGAIN belongs to the result whose save failed last, not to another file's failure after it.
    Notices notices;
    const fault::Trigger result { Id::write, fault::Operation::result }, diagnostic { Id::write, fault::Operation::diagnostic };
    notices.report (result, 1.);
    KIRIN_REQUIRE (notices.latest (result) && ! notices.latest (diagnostic));
    notices.report (diagnostic, 2.);
    KIRIN_REQUIRE (! notices.latest (result) && notices.latest (diagnostic));
    notices.resolved (diagnostic);
    KIRIN_REQUIRE (! notices.latest (result) && notices.current (2.) == Id::write);
    notices.report (result, 3.);
    KIRIN_REQUIRE (notices.latest (result));
}

inline void save()
{
    pageTellsItself();
    static_assert (checks::saveTiming());
    const auto dir = temporaryParent().getChildFile (juce::Uuid().toString());
    const auto file = dir.getChildFile ("retry.hyphameasure");
    measure_file::WriteReceipt receipt;
    measure_file::WriteDestination destination { file, &receipt };
    const std::uint8_t bytes[] { '{', '}' };
    Notices notices;
    const auto write = [&]
    {
        const bool ok = measure_file::writeResultAndReceipt (&destination, bytes, sizeof bytes) != 0;
        if (ok) notices.resolved (Id::write);
        else notices.report (fault::fromNotice (measure_file::writeNotice (KIRIN_MEASURE_FILE_IO_FAILED, false)), 1.);
        return ok;
    };
    KIRIN_REQUIRE (! dir.exists() && ! write() && ! file.exists() && ! receipt.jsonDigest);
    KIRIN_REQUIRE (notices.current (1.) == Id::write);
    KIRIN_REQUIRE (notices.current (30.999) == Id::write);
    verifyPaint (notices.current (30.999));
    KIRIN_REQUIRE (dir.createDirectory().wasOk());
    KIRIN_REQUIRE (write() && receipt.jsonDigest && file.loadFileAsString() == "{}");
    KIRIN_REQUIRE (notices.current (31.) == Id::none);
    notices.report (Id::write, 40.);
    KIRIN_REQUIRE (notices.current (40.) == Id::write);
    notices.report (Id::receipt, 42.);
    KIRIN_REQUIRE (notices.current (42.) == Id::receipt);
    KIRIN_REQUIRE (notices.current (43., false) == Id::none);
    KIRIN_REQUIRE (notices.current (100.) == Id::receipt);
    KIRIN_REQUIRE (notices.current (128.999) == Id::receipt);
    KIRIN_REQUIRE (notices.current (129.01) == Id::write);
    KIRIN_REQUIRE (notices.current (157.) == Id::write);
    KIRIN_REQUIRE (notices.current (158.) == Id::none);
    notices.report (Id::write, 160.);
    notices.report (Id::write, 161.);
    notices.dismiss (Id::write);
    KIRIN_REQUIRE (notices.current (162.) == Id::none);
    using fault::Operation;
    notices.report (Id::write, 170.);
    notices.report ({ Id::write, Operation::diagnostic }, 171.);
    notices.resolved ({ Id::write, Operation::diagnostic });
    KIRIN_REQUIRE (notices.current (172.) == Id::write);
    notices.report ({ Id::write, Operation::image }, 173.);
    notices.resolved (Id::write);
    KIRIN_REQUIRE (notices.current (174.) == Id::write);
    notices.resolved ({ Id::write, Operation::image });
    KIRIN_REQUIRE (notices.current (175.) == Id::none);
    notices.report ({ Id::settings, Operation::language }, 176.);
    notices.resolved ({ Id::settings, Operation::hover });
    KIRIN_REQUIRE (notices.current (177.) == Id::settings);
    notices.dismiss (Id::settings);
    KIRIN_REQUIRE (notices.current (178.) == Id::none);
    KIRIN_REQUIRE (file.deleteFile() && dir.deleteFile());
}

inline void helper (bool audio)
{
    static_assert (checks::helperTimeout());
    static_assert (checks::captureFailure());
    using namespace app_compare;
    using Control = PostHelperLifecycle;
    using Event = Control::Event;
    Control control;
    Notices notices;
    PostAppSnapshot view;
    const auto send = [&] (unsigned epoch, Event event)
    {
        const auto outcome = control.apply (epoch, event);
        view.phase = presentPostAppPhase (outcome.phase, outcome.reason);
        view.reason = outcome.reason;
        notices.observe (Notices::Source::app, fault::appFailure (view, true));
        return outcome.phase;
    };
    KIRIN_REQUIRE (send (1, Event::startVerified) == Control::Phase::starting);
    PostHelperAliveWatch watch;
    const PostHelperAliveWatch::Time start {};
    watch.mark (start);
    KIRIN_REQUIRE (! watch.expired (start + watch.gapLimit - std::chrono::milliseconds (1)));
    KIRIN_REQUIRE (notices.current (0.) == Id::none);
    if (audio) send (1, Event::helloVerified);
    if (watch.expired (start + watch.gapLimit)) send (1, audio ? Event::captureUnavailable : Event::timedOut);
    KIRIN_REQUIRE (notices.current (2.) == Id::none); // pending DAW return
    view.aOutputConfirmed = true;
    KIRIN_REQUIRE (send (1, Event::quiescent) == Control::Phase::idle);
    KIRIN_REQUIRE (notices.current (33.) == (audio ? Id::appAudio : Id::appTimeout));
    verifyPaint (notices.current (33.));
    KIRIN_REQUIRE (send (2, Event::startVerified) == Control::Phase::starting);
    watch.mark (start + std::chrono::seconds (34));
    KIRIN_REQUIRE (! watch.expired (start + std::chrono::seconds (35)));
    KIRIN_REQUIRE (send (2, Event::helloVerified) == Control::Phase::choosing);
    send (2, Event::sourceChosen);
    send (2, Event::startChosen);
    send (2, Event::audioReady);
    KIRIN_REQUIRE (send (2, Event::outputObserved) == Control::Phase::listening);
    KIRIN_REQUIRE (notices.current (35.) == Id::none);
}

inline void version()
{
    static_assert (checks::versionRecovery());
    using namespace signal_product;
    BuildMismatchNotice rejected;
    Notices notices;
    const auto refresh = [&] (double now, bool ready)
    {
        const auto key = rejected.recent ("project", "pre", 200) ? stoppedRegistryFeedback ("PAIR_BUILD_MISMATCH") : "";
        notices.observeMeasurement (fault::measurement (key, 0), now, ready);
    };
    notices.observeMeasurement (Id::build, 0., false);
    KIRIN_REQUIRE (notices.current (0.) == Id::build);
    notices.observeMeasurement (Id::none, 20., false);
    KIRIN_REQUIRE (notices.current (29.99) == Id::build);
    KIRIN_REQUIRE (notices.current (30.) == Id::none);
    notices.observeMeasurement (Id::build, 31., false);
    notices.observeMeasurement (Id::none, 32., true);
    KIRIN_REQUIRE (notices.current (32.) == Id::none);
    rejected.remember ("project", "pre", 100);
    KIRIN_REQUIRE (! rejected.recent ("project", "other", 200));
    refresh (33, false);
    KIRIN_REQUIRE (notices.current (33.) == Id::build);
    verifyPaint (notices.current (33.));
    notices.dismiss (Id::build);
    refresh (34, false);
    KIRIN_REQUIRE (notices.current (34.) == Id::none);
    rejected.clear ("project", "pre");
    refresh (34.5, true);
    rejected.remember ("project", "pre", 150);
    refresh (35, false);
    KIRIN_REQUIRE (notices.current (35.) == Id::build);
    rejected.clear ("project", "pre");
    refresh (36, true);
    KIRIN_REQUIRE (notices.current (36.) == Id::none);
}

inline void inputs()
{
    // The sentence, in either language, reaches the code of its own remedy.
    const auto peak = juce::String ("TP / Clip not cleared. Retry CLEAR");
    for (const auto& line : { peak, i18n::translate (peak.toRawUTF8(), i18n::Language::japanese) })
    {
        KIRIN_REQUIRE (fault::fromNotice (line) == Id::clear); // never the whole session's reset
        KIRIN_REQUIRE (fault::fromNotice ("Track: " + line) == Id::none);
    }
    metric_needle::Frame frame;
    frame.reason = "analysis_failed";
    KIRIN_REQUIRE (fault::metricFailure (frame, frame.face) == Id::source);
    frame.liveWindowPending = true;
    KIRIN_REQUIRE (fault::metricFailure (frame, frame.face) == Id::none);
    using namespace reference_ui;
    State view;
    view.comparisonSlot = 2;
    view.checkStep = SourceStep::attention;
    for (auto reason : { "reference_source_revalidating", "reference_source_read_failed", "reference_reattach_choose_source" })
    {
        view.checkRejectionCode = reason;
        KIRIN_REQUIRE (fault::referenceFailure (view) == Id::none);
    }
    view.checkRejectionCode = "unknown";
    KIRIN_REQUIRE (fault::referenceFailure (view) == Id::unknownSource);
    view.checkRejectionCode.clear();
    KIRIN_REQUIRE (fault::referenceFailure (view) == Id::unknownSource);
    view.checkStep = SourceStep::ready;
    view.cueSubstitute = CueSubstitute::lengthDiffers;
    KIRIN_REQUIRE (fault::referenceFailure (view) == Id::recordMismatch);
    view.cueSubstitute = CueSubstitute::wholeSong;
    KIRIN_REQUIRE (fault::referenceFailure (view) == Id::none);

    // The code under the page is the code of what that page says.
    State asked;
    asked.separateComparisons = true;
    asked.libraryReceived = true;
    asked.osAccess = os_access::State::ownedDisconnected;
    asked.comparisonSlot = 2;
    asked.checkStep = SourceStep::preparing;
    asked.aAvailable = true;
    asked.status = stageLine (SourceStep::sourceUnavailable, 2);
    KIRIN_REQUIRE (fault::fromNotice (asked.status) == Id::source);
    KIRIN_REQUIRE (fault::referenceFailure (asked) == Id::none); // A / DAW, playing
    asked.checkGuideRequested = true;
    KIRIN_REQUIRE (fault::referenceFailure (asked) == Id::none); // "Preparing C"
    asked.preparationOverdue = "CHECKING";
    KIRIN_REQUIRE (guide (asked).heading == "Cannot confirm Kirin OS");
    KIRIN_REQUIRE (fault::referenceFailure (asked) == Id::link);
    asked.preparationOverdue.clear();
    asked.checkStep = SourceStep::sourceUnavailable;
    KIRIN_REQUIRE (fault::referenceFailure (asked) == Id::source);

    // A partly read list is not an unloaded Reference, and its notice leaves with a good reload.
    const auto partial = juce::String ("Some Kirin OS sets were not read. Update Kirin OS and Hypha.");
    KIRIN_REQUIRE (fault::fromNotice (partial) == Id::library);
    Notices notices;
    notices.report (fault::trigger (partial), 1.);
    notices.resolved (Id::library);
    KIRIN_REQUIRE (notices.current (2.) == Id::none);
    State page;
    page.comparisonSlot = 3;
    page.songSetsIssue = "REFERENCE SETS NOT READ";
    KIRIN_REQUIRE (fault::referenceFailure (page) == Id::schema);
    page.songSets.push_back ({ "set", "SET" });
    KIRIN_REQUIRE (fault::referenceFailure (page) == Id::library);
    State targets;
    targets.comparisonSlot = 3;
    targets.targetsEnabled = true;
    targets.targets.issue = "MEASUREMENT DID NOT START";
    KIRIN_REQUIRE (fault::referenceFailure (targets) == Id::none); // never blames the audio file
}

inline int run (std::string_view option)
{
    if (option == "--fault-save") save();
    else if (option == "--fault-helper") helper (false);
    else if (option == "--fault-audio") helper (true);
    else if (option == "--fault-version") version();
    else if (option == "--fault-matrix")
    {
        static_assert (checks::catalogTiming());
        inputs();
        for (auto width : { 300, 375, 450, 600, 900 })
            for (const auto& entry : fault::table) verifyPaint (entry.id, width);
    }
    else return 1;
    return 0;
}
}
