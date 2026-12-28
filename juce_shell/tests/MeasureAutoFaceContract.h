#pragma once
#include "../src/HyphaLanguage.h"
#include "../src/HyphaObservatoryButton.h"
#include "../src/HyphaObservatoryView.h"
#include "../src/HyphaTextStyle.h"
#include "MeasureAutoFaceSizesContract.h"
#include "MeasureDeviceBufferContract.h"
#include "MeasureConfirmNameContract.h"
#include <iostream>
#include <memory>

// The AUTO face at 300x200 through 1420x1010 in both languages: nothing cut,
// nothing covered, and only the asked action stands out.
namespace hypha::tests
{
inline bool verifyAutoFaceStates()
{
    using namespace measure_face;
    constexpr int sizes[][2] { {300,200}, {600,400}, {900,600}, {1420,1010} };
    bool ok = true;
    for (const auto lang : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage current (lang);
        for (const auto& size : sizes)
        {
            const int w = size[0];
            const auto fail = [&] (const char* what, const juce::String& shown) {
                std::cerr << "AUTO face " << what << " at " << w << " "
                          << (lang == i18n::Language::english ? "en" : "ja") << " : " << shown << '\n';
                ok = false;
            };
            const auto view = std::make_unique<observatory::View> (observatory::Role::post);
            view->setVisible (true);
            view->setSize (w, size[1]);
            view->setDomain (observatory::Domain::measure);
            view->restoreMeasureMode (0);
            view->setMeasurePath (true, false, true);
            view->onSignalRequest = [] (bool, auto, auto) {};
            view->onMeasureRequest = [] (const auto&) { return false; };
            view->setSignalControls (71, true);
            juce::StringArray texts;
            std::vector<juce::Rectangle<float>> areas;
            const auto draw = [&] {
                text_style::ShownTextLog log;
                view->createComponentSnapshot (view->getLocalBounds());
                texts = log.texts();
                areas = log.areas();
                return texts.joinIntoString (" | ");
            };
            const auto child = [&] (const char* id) {
                return dynamic_cast<observatory::Button*> (view->findChildWithID (id));
            };
            const auto bright = [] (const juce::Button* b) {
                return b != nullptr && b->isColourSpecified (juce::TextButton::textColourOffId);
            };
            const auto areaOf = [&] (const juce::String& value) {
                const int at = texts.indexOf (value);
                return at < 0 ? juce::Rectangle<float>() : areas[std::size_t (at)];
            };

            // Before the first press.
            AutoSnapshot idle; idle.status = juce::String::fromUTF8 (u8"PRESS 1 · −60 dBFS");
            view->setAutoSnapshot (idle);
            auto shown = draw();
            auto* run = child ("measure-auto-run");
            auto* stop = child ("measure-auto-stop");
            if (run == nullptr || stop == nullptr) { fail ("actions missing", shown); continue; }
            if (! run->isPrimary()) fail ("start is not marked", shown);
            if (bright (stop)) fail ("stop is bright while nothing runs", shown);
            for (int i = 0; i < 6; ++i)
            {
                const auto name = lang == i18n::Language::japanese
                    ? juce::String::fromUTF8 (std::array<const char*, 6> { u8"遅延", u8"振幅", u8"ダイナミクス",
                                                                          u8"歪み", u8"ステレオ", u8"ラウドネス" }[std::size_t (i)])
                    : juce::String (MeasureLayout::inventoryTitle (i));
                if (! texts.contains (name)) fail ("category name missing", shown);
            }
            if (w == 300)
            {
                const auto brief = texts.contains (i18n::tr ("Watch the master meter while you press."))
                    ? i18n::tr ("Watch the master meter while you press.") : i18n::tr ("Wait for the Start button.");
                if (! texts.contains (brief)) fail ("short guidance missing or cut", shown);
                for (const auto* title : { "DELAY", "DYNAMICS", "STEREO" })
                {
                    const auto name = lang == i18n::Language::english ? juce::String (title)
                        : juce::String::fromUTF8 (juce::String (title) == "DELAY" ? u8"遅延"
                              : juce::String (title) == "DYNAMICS" ? u8"ダイナミクス" : u8"ステレオ");
                    if (areaOf (brief).intersects (areaOf (name))) fail ("guidance covers a name", shown);
                }
                // QUICK / FULL have no room in the row here: MENU carries the same choice.
                if (view->autoPlanMenuChoice() != 0) fail ("menu has no QUICK / FULL", shown);
                view->selectAutoPlanFromMenu (1);
                if (view->autoPlanMenuChoice() != 1) fail ("menu does not choose FULL", shown);
                view->selectAutoPlanFromMenu (0);
            }
            else if (child ("measure-auto-plan-quick") == nullptr || child ("measure-auto-plan-full") == nullptr
                     || ! child ("measure-auto-plan-quick")->isVisible() || ! child ("measure-auto-plan-full")->isVisible()
                     || view->autoPlanMenuChoice() != -1)
                fail ("QUICK and FULL are not both in the row", shown);

            // Running: stop stands out, the finished-state marks do not.
            AutoSnapshot measuring; measuring.run = 81; measuring.revision = 2;
            measuring.stage = SessionStage::measuring; measuring.status = "POST MUTE 3";
            view->setAutoSnapshot (measuring);
            shown = draw();
            if (! bright (stop)) fail ("stop is pale while measuring", shown);

            if (w == 900)
            {
                auto interrupted = measuring;
                interrupted.revision = 3;
                interrupted.stage = SessionStage::stopped;
                interrupted.status = "PARTIAL 1";
                interrupted.measured = interrupted.decided = 1;
                interrupted.resumable = true;
                interrupted.continuing = true;
                view->restoreAutoPlan (1);
                view->setAutoSnapshot (interrupted);
                if (view->autoPlanMenuChoice() != 1 || ! view->autoResumeInMenu())
                    fail ("wide FULL interruption has no QUICK/FULL/Resume menu", draw());
                int picks = 0, resumeOff = 0;
                view->onAutoPlanChanged = [&picks] (auto plan) { picks += static_cast<int> (plan == 0); };
                view->onAutoContinuationChosen = [&resumeOff] (bool resume) { resumeOff += static_cast<int> (! resume); };
                view->selectAutoPlanFromMenu (0);
                if (picks != 1 || resumeOff != 1 || view->autoPlanMenuChoice() != 0)
                    fail ("selecting QUICK in the wide menu must clear Resume and set the next plan", draw());
                view->onAutoPlanChanged = {};
                view->onAutoContinuationChosen = {};
            }

            // Finished with two kinds of gaps, then with one kind only.
            AutoSnapshot done; done.run = 81; done.revision = 7; done.stage = SessionStage::complete;
            done.status = "PARTIAL 8 CPU STATE UNKNOWN COUNT"; done.measured = 381; done.decided = 389;
            done.unfound = 5; done.fileToken = 71;
            for (int i = 0; i < 6; ++i)
                done.rows.push_back ({ MeasureLayout::inventoryTitle (i), {}, {}, {}, {} });
            view->setAutoSnapshot (done);
            view->setMeasureFilePresentation (71);
            shown = draw();
            const auto count = [] (const char* key, int n) {
                return i18n::tr (key).replace ("{count}", juce::String (n));
            };
            const auto whole = count ("Items with nothing to measure {count}", 5) + "  /  " + count ("Unread items {count}", 3);
            const auto brief = count ("Nothing to measure {count}", 5) + " / " + count ("Unread {count}", 3);
            const bool full = shown.contains (whole), shorter = texts.contains (brief),
                       total = texts.contains (count ("Gaps {count}", 8));
            if (w >= 900 ? ! full : w == 600 ? ! (full || shorter) : ! (shorter || total))
                fail ("gap counts missing or cut", shown);
            if (bright (stop)) fail ("stop is bright after the run", shown);
            if (auto* save = child ("measure-save-result"); save == nullptr || ! save->isVisible())
                fail ("save missing", shown);
            else
            {
                const MeasureLayout layout (view->autoContentBounds());
                if (w == 600 && (save->getX() < layout.rail.getX() || save->getRight() > layout.rail.getRight()))
                    fail ("save leaves the right column", save->getBounds().toString());
                const auto word = i18n::tr (save->getButtonText());
                if (! texts.contains (word)) fail ("save word cut", shown);
                if (! save->isPrimary() || run->isPrimary()) fail ("Save not primary before write", shown);
                view->setSavedAutoFilePresentation (0);  // failed or JSON-only write never confirms both
                if (! save->isPrimary()) fail ("failed write looked saved", shown);
                view->setSavedAutoFilePresentation (70);
                if (! save->isPrimary()) fail ("a different token looked saved", shown);
                view->setSavedAutoFilePresentation (71);
                shown = draw();
                if (save->isPrimary() || ! run->isPrimary() || ! texts.contains (i18n::tr ("Saved")))
                    fail ("confirmed receipt did not restore AUTO priority and badge", shown);
                // H879: the rail names the saved result only while this page is shown and the DAW is stopped.
                const auto names = [&view] {
                    const auto text = view->footerStatusForTest();
                    return text == "Partial result saved" || text == juce::String::fromUTF8 (u8"一部結果を保存済み");
                };
                if (! names()) fail ("rail does not name the saved result", view->footerStatusForTest());
                KirinObservatoryFrame playing {};
                playing.version = KIRIN_OBSERVATORY_FRAME_VERSION; // an unversioned frame is ignored
                playing.meter.state = KIRIN_METER_SESSION_ACTIVE;
                view->setObservatoryFrame (playing, true);
                if (names()) fail ("rail keeps the saved result while the DAW plays", view->footerStatusForTest());
                playing.meter.state = KIRIN_METER_SESSION_PAUSED;
                view->setObservatoryFrame (playing, true);
                if (! names()) fail ("rail loses the saved result after the DAW stops", view->footerStatusForTest());
                view->setDomain (observatory::Domain::time);
                if (names()) fail ("rail keeps the saved result on another page", view->footerStatusForTest());
                view->setDomain (observatory::Domain::measure);
                shown = draw();
                auto reopened = std::make_unique<observatory::View> (observatory::Role::post);
                reopened->setVisible (true); reopened->setSize (w, size[1]);
                reopened->setDomain (observatory::Domain::measure); reopened->restoreMeasureMode (0u); reopened->setMeasurePath (true, false, true);
                reopened->setAutoSnapshot (done); reopened->setMeasureFilePresentation (71);
                reopened->setSavedAutoFilePresentation (71); // existing processor supplies the matching receipt
                auto* savedAgain = dynamic_cast<observatory::Button*> (reopened->findChildWithID ("measure-save-result"));
                if (savedAgain == nullptr || ! savedAgain->isVisible() || savedAgain->isPrimary()
                    || i18n::tr (savedAgain->getButtonText()) != i18n::tr ("Saved"))
                    fail ("reopening the same live result lost the badge", shown);
                auto next = done; next.run = 82; next.fileToken = 72;
                view->setAutoSnapshot (next); view->setMeasureFilePresentation (72);
                if (! save->isPrimary() || run->isPrimary())
                    fail ("old receipt affected a fresh equal-count result", draw());
                view->setAutoSnapshot (done); view->setMeasureFilePresentation (71);
            }
            done.unfound = 0; done.revision = 8;
            view->setAutoSnapshot (done);
            shown = draw();
            if (shown.contains (count ("Nothing to measure {count}", 0))
                || shown.contains (count ("Items with nothing to measure {count}", 0)))
                fail ("a zero count is shown", shown);

            // Finished without gaps: the path is whole, or the PRE part alone.
            done.status = {}; done.measured = 389; done.revision = 9;
            view->setAutoSnapshot (done);
            shown = draw();
            const auto pre = i18n::tr ("PRE: PAIRED");
            const auto path = i18n::tr ("DAW: STOPPED") + "    " + pre;
            if (! texts.contains (path) && ! texts.contains (pre)
                && ! (texts.contains (i18n::tr ("DAW: STOPPED")) && texts.contains (pre)))
                fail ("finished path cut", shown);

            // A test signal that still holds POST muted keeps Stop bright.
            view->setSignalControls (71, false, "BLOCKED SIGNAL OUTPUT");
            done.revision = 10;
            view->setAutoSnapshot (done);
            if (! bright (stop)) fail ("stop is pale while POST is still muted", draw());
        }
    }
    const bool sized = verifyAutoFaceSizes();
    const bool named = verifyConfirmNames();
    return verifyDeviceBufferPrompt() && sized && named && ok;
}
}
