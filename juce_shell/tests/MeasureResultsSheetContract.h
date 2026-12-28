#pragma once
// "View results" beside Save result: offered for a finished SOUND, AUTO or SIGNAL reading
// (complete, partial, stopped), opens the values and conditions, closes back, and survives
// playback and tab changes until the next measurement begins.
// KIRIN_HYPHA_RESULTS_OUT=<dir> writes the Japanese 900x600 faces before and after the press.
#include "SoundHeroCases.h"
#include "MeasureAutoRealRun1223.h"
#include "../src/signal/ProductReadingKeep.h"
#include "../src/HyphaMeasureOpen.h"
#include "../src/HyphaSignalMuteNotice.h"
#include "../src/HyphaTextLookAndFeel.h"
#include "../src/signal/AutoCpuWindowCount.h"
#include <memory>

namespace hypha::signal_product
{
#include "../src/signal/ProductAutoLoad.h"
}

namespace hypha::tests
{
namespace results_sheet_cases
{
inline const char* at = "";
inline bool fail (const juce::String& what) { std::cerr << "View results: " << what << " (" << at << ")\n"; return false; }
inline juce::Button* button (observatory::View& view, const char* id)
{
    return dynamic_cast<juce::Button*> (view.findChildWithID (id));
}
inline bool offered (observatory::View& view)
{
    auto* b = button (view, "measure-view-results");
    return b != nullptr && b->isVisible();
}
inline bool picture (observatory::View& view, const juce::String& name)
{
    const auto out = juce::SystemStats::getEnvironmentVariable ("KIRIN_HYPHA_RESULTS_OUT", {});
    if (out.isEmpty() || view.getWidth() != 900) return true;
    const auto language = i18n::current() == i18n::Language::japanese ? "-ja" : "-en";
    const juce::File root (out);
    if (! root.createDirectory().wasOk()) return false;
    const auto file = root.getChildFile (name + language + ".png");
    file.deleteFile();
    juce::FileOutputStream stream (file);
    return stream.openedOk()
        && juce::PNGImageFormat().writeImageToStream (view.createComponentSnapshot (view.getLocalBounds()), stream);
}
// The first screen of the list holds a measured value: the first line with a number after
// "Measured values" ends above the fold.
inline bool valueOnFirstScreen (const measure_face::ResultSheet& sheet)
{
    using Kind = measure_face::ResultSheetData::Kind;
    const auto bottoms = sheet.rowBottoms();
    bool values = false;
    for (std::size_t i = 0, shown = 0; i < sheet.data().lines.size(); ++i)
    {
        const auto& line = sheet.data().lines[i];
        if (line.cells.isEmpty()) continue;
        const auto at_ = shown++;
        if (line.kind == Kind::heading && line.cells[0] == i18n::tr ("Measured values")) values = true;
        else if (values && (line.kind == Kind::row || line.kind == Kind::pair)
                 && line.cells[line.kind == Kind::row && line.cells.size() == 5 ? 3 : 1].containsAnyOf ("0123456789"))
            return bottoms[at_] <= sheet.firstScreenHeight();
    }
    return false;
}
// The button stands clear of every other control, and the sheet draws every word whole.
inline bool opensAndCloses (observatory::View& view, const juce::String& name, const juce::StringArray& holds)
{
    for (const int width : { 900, 750, 600 }) // 300%, 250%, 200%
    {
        view.setSize (width, width * 2 / 3);
        view.resized();
        if (! offered (view)) return fail (name + " not offered at " + juce::String (width));
        auto* view_ = button (view, "measure-view-results");
        if (view.getComponentAt (view_->getBounds().getCentre()) != view_) return fail (name + " button covered");
        for (auto* other : view.getChildren())
            if (other != view_ && other->isVisible() && other->getComponentID().startsWith ("measure-")
                && other->getComponentID() != "measure-auto-inventory"
                && view_->getBounds().intersects (other->getBounds()))
                return fail (name + " overlaps " + other->getComponentID() + " at " + juce::String (width));
        if (! picture (view, name + "-1-before")) return fail ("picture");
        view_->onClick();
        auto* sheet = dynamic_cast<measure_face::ResultSheet*> (view.findChildWithID ("measure-results-sheet"));
        if (sheet == nullptr || ! sheet->isVisible()) return fail (name + " did not open");
        juce::String all = sheet->data().title + "\n";
        for (const auto& line : sheet->data().lines) all += line.cells.joinIntoString (" | ") + "\n";
        for (const auto& words : holds)
            if (! all.contains (words)) { std::cerr << all; return fail (name + " lacks " + words); }
        if (! valueOnFirstScreen (*sheet)) { std::cerr << all; return fail (name + " opens without a value at " + juce::String (width)); }
        auto* keep = dynamic_cast<juce::Button*> (sheet->findChildWithID ("measure-results-save"));
        auto* shut = sheet->findChildWithID ("measure-results-close");
        if (keep == nullptr || ! keep->isVisible() || shut == nullptr || keep->getBounds().intersects (shut->getBounds()))
            return fail (name + " has no Save result beside Close at " + juce::String (width));
        {
            text_style::ShownTextLog shown;
            view.createComponentSnapshot (view.getLocalBounds());
            for (int i = 0; i < shown.texts().size(); ++i)
                if (shown.texts()[i].contains (juce::String::fromUTF8 (u8"…")))
                    return fail (name + " cut at " + juce::String (width) + ": " + shown.texts()[i] + " in "
                                 + shown.areas()[std::size_t (i)].toNearestInt().toString());
        }
        if (! picture (view, name + "-2-after")) return fail ("picture");
        auto* close = dynamic_cast<juce::Button*> (sheet->findChildWithID ("measure-results-close"));
        if (close == nullptr) return fail ("no close");
        close->onClick();
        if (sheet->isVisible() || ! offered (view)) return fail (name + " did not return");
        auto* first = dynamic_cast<observatory::Button*> (view_);
        auto* save = dynamic_cast<observatory::Button*> (button (view, "measure-save-result"));
        if (first == nullptr || (save != nullptr && save->isVisible() && save->isLead()))
            return fail (name + " two first actions");
        if (! name.contains ("partial") && ! name.contains ("stopped") && ! first->isLead())
            return fail (name + " does not lead");
    }
    for (const int width : { 450, 300 })
    {
        view.setSize (width, width * 2 / 3);
        view.resized();
        if (offered (view)) return fail (name + " offered where the row has no room, at " + juce::String (width));
    }
    view.setSize (900, 600);
    view.resized();
    if (! offered (view)) return fail (name + " did not come back with the room");
    return true;
}
inline std::unique_ptr<observatory::View> face (std::uint8_t mode)
{
    std::unique_ptr<observatory::View> view (new observatory::View (observatory::Role::post));
    view->setVisible (true);
    view->setSize (900, 600);
    view->setDomain (observatory::Domain::measure);
    view->restoreMeasureMode (mode);
    view->onMeasureSaveFile = [] (std::uint64_t) {};
    view->readResultContext = [mode] (std::uint64_t token) {
        juce::StringArray context = token != 0 && mode == 1
            ? juce::StringArray { "2026-12-27 09:40:00", "REAPER", "VST3", "48000 Hz", "512 samples" }
            : juce::StringArray { token != 0 ? "2026-12-27 09:40:00" : "", "", "", "", "" };
        if (mode == 1 || token == 0) context.addArray (juce::StringArray { "Mix bus", "Before chain", "pre-1", "project-a", "4" });
        return context;
    };
    return view;
}
namespace followup { inline bool stoppedSignal (observatory::View&); inline bool flatDotsSeen (observatory::View&); }
inline bool sound()
{
    at = "SOUND";
    for (const bool gap : { false, true })
    {
        const auto view = face (1);
        if (offered (*view)) return fail ("offered before a reading");
        KirinMeterSession meter {}; meter.measurement_epoch = 5; meter.generation = 9;
        auto values = sound_hero_cases::song (4., 0., gap);
        if (gap) values.points[3].delta_lu = std::numeric_limits<double>::quiet_NaN();
        view->setMeasureFilePresentation (73);
        view->setMeasureSound (values, {}, sound_hero_cases::summary (values));
        view->rememberSoundResult (73, sound_hero_cases::summary (values), "09:40:00", meter, values);
        if (! view->showFinishedSound (73, meter)) return fail ("not finished");
        juce::StringArray holds { "REAPER", "48000 Hz", "512 samples", "2026-12-27", "LUFS-M",
                                  display_number::fixed (values.points[values.count - 1].post_lufs_m, 1) };
        if (gap) holds.add ("---");
        if (! opensAndCloses (*view, gap ? "sound-gap" : "sound", holds)) return false;
        // Playback starts again and the pair is not read yet: the last reading stays.
        view->resumeSound();
        view->setMeasureFilePresentation (0);
        view->setMeasureSound ({}, "Waiting for the same 400 ms through PRE and POST.", {});
        if (! offered (*view)) return fail ("lost by playback");
        view->restoreMeasureMode (0);
        if (offered (*view)) return fail ("shown for AUTO");
        view->setDomain (observatory::Domain::level);
        view->setDomain (observatory::Domain::measure);
        view->restoreMeasureMode (1);
        if (! offered (*view)) return fail ("lost by a tab change");
        // An open sheet keeps what was opened while new values arrive.
        view->openResultSheet();
        auto* sheet = dynamic_cast<measure_face::ResultSheet*> (view->findChildWithID ("measure-results-sheet"));
        const auto lines = sheet->data().lines.size();
        view->setMeasureSound (sound_hero_cases::song (0., 0., false), {}, {});
        if (! sheet->isVisible() || sheet->data().lines.size() != lines) return fail ("sheet changed by playback");
        // The editor closes and opens again: the copy the processor holds is still there.
        std::shared_ptr<void> kept;
        view->keepResultsIn (kept);
        const auto again = face (1);
        again->keepResultsIn (kept);
        again->resized();
        if (! offered (*again)) return fail ("lost by closing the editor");
        // Another PRE now: the sheet says which pair the reading came from.
        again->readResultContext = [] (std::uint64_t) {
            return juce::StringArray { "", "", "", "", "", "Mix bus", "Other", "pre-2", "project-a", "4" }; };
        again->openResultSheet();
        auto* reopened = dynamic_cast<measure_face::ResultSheet*> (again->findChildWithID ("measure-results-sheet"));
        bool earlier = false, named = false;
        for (const auto& line : reopened->data().lines)
        {
            earlier = earlier || line.cells[0] == i18n::tr ("Result from an earlier pair");
            named = named || line.cells.contains ("Before chain");
        }
        if (! earlier || ! named) return fail ("earlier pair not said");
        view->forgetResultRecords();
        if (offered (*view) || sheet->isVisible()) return fail ("kept after reset");
    }
    return true;
}
inline bool automatic()
{
    using namespace measure_face;
    at = "AUTO";
    const auto real = real_run_1223::view();
    for (const auto* state : { "complete", "partial", "stopped" })
    {
        const auto view = face (0);
        auto run = real;
        run.run = run.autoObservedRun = 5;
        run.pair = { "Mix bus", "Before chain", "pre-1", "project-a", "4" };
        run.fileToken = 9;
        const juce::String name (state);
        run.stage = name == "stopped" ? SessionStage::stopped : SessionStage::complete;
        run.status = name == "partial" ? "PARTIAL 3" : name == "complete" ? "COMPLETE" : "STOP";
        if (name == "stopped")
        {
            run.ended = true; run.interruptedRun = 5;
            run.endCause = std::uint8_t (signal_product::wait_cause::Cause::userStop);
        }
        view->setAutoSnapshot (run);
        view->setMeasureFilePresentation (9);
        juce::StringArray holds { "48000 Hz", "512 samples", "VST3", "2026-12-27" };
        if (name == "stopped") holds.add (i18n::tr ("Stopped part-way"));
        if (name == "complete") holds.add (i18n::tr ("MEASUREMENT COMPLETE"));
        if (! opensAndCloses (*view, "auto-" + name, holds)) return false;
        if (name != "complete")
        {   // Right under the title: why it stopped, what is kept and what to press.
            view->openResultSheet();
            auto* sheet = dynamic_cast<measure_face::ResultSheet*> (view->findChildWithID ("measure-results-sheet"));
            const auto& lines = sheet->data().lines;
            const auto* run_ = button (*view, "measure-auto-run");
            if (lines.size() < 2 || lines[0].kind != ResultSheetData::Kind::note
                || ! lines[1].cells[0].contains (i18n::tr ("Results so far can be saved."))
                || lines[1].cells[0].length() <= i18n::tr ("Results so far can be saved.").length() + 4)
                return fail (name + " does not say what to do next");
            // A button that cannot be pressed now is not offered as the next press.
            const auto name_ = run_ == nullptr ? juce::String() : i18n::tr (run_->getButtonText());
            if (run_ != nullptr && ! run_->isEnabled() && (lines[1].cells[0].contains ("Press \"" + name_)
                    || lines[1].cells[0].contains (name_ + juce::String::fromUTF8 (u8"」を押します"))))
                return fail (name + " asks for a button that cannot be pressed: " + lines[1].cells[0]);
            view->closeResultSheet();
        }
        view->setMeasurePath (true, true, true);
        view->setMeasureFilePresentation (0);
        view->restoreMeasureMode (1);
        view->restoreMeasureMode (0);
        if (! offered (*view)) return fail ("lost by playback or a tab change");
        auto next = AutoSnapshot {};
        next.run = 6; next.revision = 1; next.stage = SessionStage::measuring;
        view->setAutoSnapshot (next);
        if (offered (*view)) return fail ("kept after the next measurement began");
    }
    return true;
}
inline bool signal()
{
    using namespace measure_face;
    at = "SIGNAL";
    const auto real = real_run_1223::view();
    SignalSnapshot measured;
    for (const auto& point : real.points)
    {
        if (point.selection.recipeCode != 11 || ! point.selectable()) continue;
        measured.selection = point.selection;
        measured.selection.locked = true;
        signal_product::measured::levelGrid (real, measured, point); // the product's own series builder
        if (! measured.results.empty()) break;
    }
    if (measured.results.empty()) return fail ("no real series");
    measured.plans = { measured.selection };
    measured.viewingPlan = false;
    measured.pair = { "Mix bus", "Before chain", "pre-1", "project-a", "4" };
    bool pending = false;
    for (const auto* state : { "complete", "partial", "stopped" })
    {
        const juce::String name (state);
        auto s = measured;
        s.status = name == "stopped" ? "STOP" : "COMPLETE";
        if (name == "partial")
        {
            s.status = "PARTIAL UNSETTLED";
            s.results.front().bins.front().coherent = false;
        }
        // The product marks a take that stopped on its own as interrupted, with its cause.
        if (name == "stopped") s.takeInterrupted = true, s.endCause = std::uint8_t (signal_product::wait_cause::Cause::callbackGap);
        const auto view = face (2);
        auto run = real;
        run.run = s.selection.origin.run;
        view->setAutoSnapshot (run);
        view->setSignalSnapshot (s);
        view->setMeasureFilePresentation (31);
        view->refreshResultRecord();
        juce::StringArray holds { "48000 Hz", "512 samples", "VST3", "dBFS" };
        if (name == "partial") holds.add ("---");
        if (! opensAndCloses (*view, "signal-" + name, holds)) return false;
        bool follow = name != "stopped" || followup::stoppedSignal (*view);
        if (name == "complete") follow = followup::flatDotsSeen (*view);
        if (! follow) pending = true;
        view->setMeasurePath (true, true, true);
        view->setMeasureFilePresentation (0);
        view->restoreMeasureMode (1);
        view->restoreMeasureMode (2);
        view->setSignalSnapshot (s);
        if (! offered (*view)) return fail ("lost by playback or a tab change");
        view->setAutoSnapshot (run); // changing the mode drops the list; the next poll brings it back
        s.startTake (44, false);
        s.results.clear(); // the next take starts without the last one's series
        view->setSignalSnapshot (s);
        if (offered (*view)) return fail ("kept after the next measurement began");
    }
    return ! pending;
}
#include "MeasureResultsSheetAudit.h"
#include "MeasureResultsSheetFollowups.h"
}
inline bool verifyMeasureResultsSheet()
{
    {
        const i18n::ScopedLanguage english (i18n::Language::english);
        bool ok = results_sheet_cases::audit::verify();
        ok = results_sheet_cases::followup::verify() && ok;
        if (! ok) return false;
    }
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage scoped (language);
        if (! results_sheet_cases::sound() || ! results_sheet_cases::automatic() || ! results_sheet_cases::signal())
            return false;
    }
    return true;
}
}
