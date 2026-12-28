#pragma once
#include "ReferenceGuideContractTest.h"
#include "../src/HyphaReferenceAppEntry.h"
#include "../src/HyphaKirinPopupMenu.h"

// 目で見て判定する絵（殻と本体の本物の描画）。直し前の source でも同じ file が組めるように、今ある口だけを使う。
namespace hypha::tests
{
template <class C>
auto snapshotFooter (C& component, juce::Rectangle<int> footer, int) -> decltype (component.footerWouldCutStatus (footer))
{ return ! component.wantsReferenceStatusInPanel() && ! component.footerWouldCutStatus (footer); }
template <class C>
bool snapshotFooter (C& component, juce::Rectangle<int>, long) { return ! component.wantsReferenceStatusInPanel(); }

inline void exportReferenceStallSnapshots (const juce::File& directory)
{
    using namespace reference_guide_contract;
    using Step = reference_ui::SourceStep;
    directory.createDirectory();

    auto c = named ("ready");
    c.separateComparisons = c.libraryReceived = c.osOnline = c.aAvailable = true;
    c.comparisonSlot = 2; c.bSelected = false; c.audibleComparisonSlot = 0;
    c.versionStep = c.checkStep = Step::preparing;
    c.versionReady = c.checkReady = false;
    c.visualTimeline.reset();
    c.actionText = "OPEN REFERENCE"; c.action = { reference_ui::ActionKind::openReference, {} };
    c.rolePreparation.state = "pending"; c.rolePreparation.step = "queued";
    c.preparationOverdue = "CHECKING";
    auto cMissing = c;
    cMissing.preparationOverdue.clear();
    cMissing.rolePreparation.state = "unavailable";
    cMissing.rolePreparation.reason = "source_unavailable";

    auto b = named ("ready");
    b.separateComparisons = b.libraryReceived = b.osOnline = b.aAvailable = true;
    b.comparisonSlot = 3; b.bSelected = false; b.audibleComparisonSlot = 0;
    b.songs = { { "song-a", "Synthetic reference song" } };
    b.songId = "song-a"; b.songFacts.resize (1);
    b.referenceStep = Step::preparing; b.referenceReady = false;
    b.rolePreparation = cMissing.rolePreparation;
    b.action = {}; b.actionText.clear();

    const auto write = [&] (juce::Component& shell, const juce::String& name, juce::Point<int> size)
    {
        const auto image = shell.createComponentSnapshot (shell.getLocalBounds(), true, size.x >= 900 ? 2.0f : 1.0f);
        const auto file = directory.getChildFile (name + "-" + juce::String (size.x) + "x" + juce::String (size.y) + ".png");
        file.deleteFile();
        juce::FileOutputStream stream (file);
        require (stream.openedOk() && juce::PNGImageFormat().writeImageToStream (image, stream), "write " + file.getFullPathName());
    };
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage scoped (language);
        const juce::String tag (language == i18n::Language::japanese ? "ja" : "en");
        for (const auto size : { juce::Point<int> (600, 400), juce::Point<int> (900, 600) })
        {
            const auto context = presentation::forEditor (size.x, size.y);
            for (const auto& [name, state] : { std::pair { "c-waiting", &c }, std::pair { "c-not-found", &cMissing },
                                               std::pair { "b-not-found", &b } })
            {
                const std::unique_ptr<observatory::View> shellHeap (new observatory::View (observatory::Role::post));
                auto& shell = *shellHeap;
                shell.setSize (size.x, size.y);
                shell.setDomain (observatory::Domain::reference);
                shell.setExternalAnalysisBodyActive (true);
                const auto body = shell.analysisBodyBounds();
                reference_ui::Component component;
                component.setPresentationContext (context);
                shell.addAndMakeVisible (component);
                component.setBounds (body);
                component.setState (*state);
                if (state->comparisonSlot == 3 && snapshotFooter (component, shell.statusStripBounds(), 0))
                {
                    component.setStatusInFooter (true);
                    auto& strip = component.footerStatusStrip();
                    shell.addAndMakeVisible (strip);
                    strip.setInFooter (true);
                    strip.setBounds (shell.statusStripBounds());
                }
                write (shell, tag + "-" + name, size);
            }
            for (const auto& [name, phase] : { std::pair { "app-idle", app_compare::PostAppSnapshot::Phase::idle },
                                               std::pair { "app-choosing", app_compare::PostAppSnapshot::Phase::choosing } })
            {
                const std::unique_ptr<observatory::View> shellHeap (new observatory::View (observatory::Role::post));
                auto& shell = *shellHeap;
                shell.setSize (size.x, size.y);
                shell.setDomain (observatory::Domain::reference);
                shell.setExternalAnalysisBodyActive (true);
                app_compare::PostAppSnapshot app;
                app.twoMix = app.hostLive = true;
                app.phase = phase;
                app.generation = phase == app_compare::PostAppSnapshot::Phase::idle ? 0 : 2;
                reference_ui::AppEntry rail;
                rail.setPresentationContext (context);
                shell.addAndMakeVisible (rail);
                rail.layoutIn (shell.analysisBodyBounds(), app, false, false, false);
                write (shell, tag + "-" + name, size);
            }
            {
                // 比較メニュー：アプリを聴いているが DAW が止まっている（「音量合わせ」が押せない）。
                app_compare::PostAppSnapshot app;
                app.twoMix = app.hostLive = app.appSignal = app.appFrameReceived = true;
                app.phase = app_compare::PostAppSnapshot::Phase::listening;
                app.generation = 3; app.selectedPid = 42; app.matchPercent = 100;
                auto menu = reference_ui::compareMenuItems ("Synthetic player", false, true);
                menu = reference_ui::withRefusals (menu, app, app_compare::DawPlaybackView::stopped, "Synthetic player");
                auto& painter = kirin_popup::appearance();
                const auto options = juce::PopupMenu::Options();
                const int border = painter.getPopupMenuBorderSize();
                int width = 420, height = 0;  // 本物のメニューと同じく、一番長い行の幅まで広げる
                for (juce::PopupMenu::MenuItemIterator it (menu); it.next();)
                {
                    int ideal = 0, line = 0;
                    painter.getIdealPopupMenuItemSize (it.getItem().text, it.getItem().isSeparator, ui_contract::pairMenuItemHeight, ideal, line);
                    height += line;
                    width = juce::jmax (width, ideal);
                }
                const float scale = size.x >= 900 ? 2.0f : 1.0f;
                juce::Image image (juce::Image::ARGB, juce::roundToInt ((width + 2 * border) * scale),
                                   juce::roundToInt ((height + 2 * border) * scale), true);
                juce::Graphics g (image);
                g.addTransform (juce::AffineTransform::scale (scale));
                painter.drawPopupMenuBackground (g, width + 2 * border, height + 2 * border);
                int y = border;
                for (juce::PopupMenu::MenuItemIterator it (menu); it.next();)
                {
                    int ideal = 0, line = 0;
                    painter.getIdealPopupMenuItemSize (it.getItem().text, it.getItem().isSeparator, ui_contract::pairMenuItemHeight, ideal, line);
                    painter.drawPopupMenuItemWithOptions (g, { border, y, width, line }, false, it.getItem(), options);
                    y += line;
                }
                const auto file = directory.getChildFile (tag + "-compare-menu-" + juce::String (size.x) + "x" + juce::String (size.y) + ".png");
                file.deleteFile();
                juce::FileOutputStream stream (file);
                require (stream.openedOk() && juce::PNGImageFormat().writeImageToStream (image, stream), "write menu");
            }
        }
    }
}
}
