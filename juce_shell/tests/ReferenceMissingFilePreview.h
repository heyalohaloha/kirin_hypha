#pragma once
#include "ReferenceGuideContractTest.h"
#include "../src/HyphaReferenceStatusModel.h"
#include "../src/HyphaTheme.h"

// C のファイルが見つからない時：状態の行と「Kirin OSのReferenceを開く」の釦が重ならず、どちらも欠けない（Logic 200% の絵）。
namespace hypha::tests
{
inline void verifyReferenceMissingFileStatus()
{
    using namespace reference_guide_contract;
    auto c = named ("ready");
    c.separateComparisons = c.libraryReceived = c.osOnline = c.aAvailable = true;
    c.comparisonSlot = 2; c.bSelected = false; c.audibleComparisonSlot = 0;
    c.versionStep = c.checkStep = reference_ui::SourceStep::preparing;
    c.versionReady = c.checkReady = false;
    c.visualTimeline.reset();
    c.rolePreparation.state = "unavailable";
    c.rolePreparation.reason = "source_unavailable";
    c.action.kind = reference_ui::ActionKind::openReference;
    c.actionText = "OPEN REFERENCE";
    const auto preview = juce::SystemStats::getEnvironmentVariable ("KIRIN_HYPHA_REFERENCE_STATUS_PREVIEW_DIR", {});
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage scoped (language);
        for (const auto size : { juce::Point<int> (600, 400), juce::Point<int> (900, 600), juce::Point<int> (300, 200) })
        {
            const std::unique_ptr<observatory::View> shellHeap (new observatory::View (observatory::Role::post));
            auto& shell = *shellHeap;
            shell.setSize (size.x, size.y);
            shell.setDomain (observatory::Domain::reference);
            shell.setExternalAnalysisBodyActive (true);
            const auto body = shell.analysisBodyBounds();
            reference_ui::Component component;
            component.setPresentationContext (presentation::forEditor (size.x, size.y));
            component.setSize (body.getWidth(), body.getHeight());
            component.setState (c);
            component.setStatusInFooter (! component.footerWouldCutStatus (shell.statusStripBounds()));
            juce::Image image (juce::Image::ARGB, body.getWidth() * 2, body.getHeight() * 2, true);
            juce::Graphics graphics (image);
            graphics.addTransform (juce::AffineTransform::scale (2.0f));
            component.paintEntireComponent (graphics, true);
            const auto* action = component.footerStatusStrip().findChildWithID ("reference-action");
            require (language != i18n::Language::japanese || size.x != 600 || (action != nullptr && action->isVisible()
                         && action->getHeight() >= 20 && action->getY() >= 20
                         && action->getBottom() <= component.footerStatusStrip().getHeight()),
                     "Open REFERENCE has its own 20 px line under the status words: "
                         + (action != nullptr ? action->getBounds().toString() : juce::String ("none"))
                         + " in " + component.footerStatusStrip().getBounds().toString() + " at " + juce::String (size.x));
            if (preview.isNotEmpty())
            {
                const juce::File directory (preview);
                require (directory.createDirectory().wasOk(), "create status preview directory");
                const auto file = directory.getChildFile (juce::String (language == i18n::Language::japanese ? "ja-" : "en-")
                                                          + juce::String (size.x) + "x" + juce::String (size.y) + ".png");
                juce::FileOutputStream stream (file);
                require (stream.setPosition (0) && stream.truncate().wasOk()
                             && juce::PNGImageFormat().writeImageToStream (image, stream), "write status preview");
            }
        }
    }
}
}
