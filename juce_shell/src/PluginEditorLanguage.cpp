#include "PluginEditor.h"
#include "HyphaFaultTriggers.h"
#include <functional>

void KirinHyphaEditor::syncLanguage (bool layOutOnChange)
{
    // A hosted editor shows the language chosen in MENU, or the system's until a choice is made.
    // Tests and tools keep the language they set (English unless they set one): they run outside
    // a plug-in wrapper, or hold the language while they simulate one.
    if (processorRef.wrapperType != juce::AudioProcessor::wrapperType_Undefined
        && ! hypha::i18n::languageHeld())
        hypha::i18n::setCurrent (hypha::LanguagePreference::shared().language());
    if (appliedLanguageRevision == hypha::i18n::revision())
        return;
    appliedLanguageRevision = hypha::i18n::revision();
    if (layOutOnChange)
        applyLanguage();
}

void KirinHyphaEditor::applyLanguage()
{
    // Components keep their English and translate where they draw (INV-S40), but text widths
    // change with the language: every component lays out again inside its current bounds, then
    // the editor repaints. Menus, tooltips and the feedback strip translate as they are shown.
    std::function<void (juce::Component&)> layOut = [&layOut] (juce::Component& component)
    {
        component.resized();
        for (auto* child : component.getChildren())
            layOut (*child);
    };
    observatoryView.refreshFeedbackLanguage();
    layOut (*this);
    repaint();
}

void KirinHyphaEditor::addLanguageMenu (juce::PopupMenu& menu) const
{
    // Each language is named in itself, so either can be found whichever one is showing.
    const auto japanese = hypha::i18n::current() == hypha::i18n::Language::japanese;
    juce::PopupMenu languages;
    languages.addItem (languageEnglishAction, "English", true, ! japanese);
    languages.addItem (languageJapaneseAction, juce::String::fromUTF8 (u8"日本語"), true, japanese);
    menu.addSubMenu ("Language", languages);
}

bool KirinHyphaEditor::handleLanguageMenu (int result)
{
    if (result != languageEnglishAction && result != languageJapaneseAction)
        return false;
    const auto language = result == languageJapaneseAction ? hypha::i18n::Language::japanese
                                                           : hypha::i18n::Language::english;
    if (!hypha::i18n::languageHeld())
        pendingLanguageWrite = hypha::LanguagePreference::shared().setLanguageDeferred(language);
    hypha::i18n::setCurrent (language);
    syncLanguage();
    return true;
}

void KirinHyphaEditor::reportPreferenceWrites()
{
    const auto reportPreference = [this](hypha::ui_write::Receipt& receipt, const char* failure)
    {
        if (!hypha::ui_write::Queue::finished(receipt)) return;
        if (receipt->load() == hypha::ui_write::Queue::Result::failed
            || receipt->load() == hypha::ui_write::Queue::Result::cancelled)
            showRefusal(failure);
        else feedbackStrip.faults.resolved (hypha::fault::trigger (failure));
        receipt.reset();
    };
    reportPreference(pendingLanguageWrite, "Language changed for this session only");
    reportPreference(pendingHoverHelpWrite, "Hover help changed for this session only");
    reportPreference(pendingVuWrite, "VU calibration could not be saved. Previous setting retained.");
}
