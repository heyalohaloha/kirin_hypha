#include "PluginEditor.h"
#include "HyphaFeedbackLink.h"
#include "HyphaBuildIdentity.h"
#include "HyphaChainTimingPreference.h"
#include "HyphaChainTimingText.h"
#include "HyphaLocalBlindUiContract.h"
#include "HyphaOperatingSystemText.h"
#include "HyphaPluginFormat.h"
#include "HyphaUpdateContract.h"

#if JUCE_MAC
 #include <sys/sysctl.h>
#endif

namespace
{
namespace update = hypha::update_information;
#if JUCE_DEBUG
constexpr int pdcValidationAction = 900;
#endif
juce::String toString (std::string_view value)
{
    return juce::String::fromUTF8 (value.data(), static_cast<int> (value.size()));
}

#if JUCE_MAC
std::string systemControlText (const char* name)
{
    char value[64] {};
    auto size = sizeof (value) - 1;
    return sysctlbyname (name, value, &size, nullptr, 0) == 0 ? std::string (value) : std::string {};
}
#endif

// The reported OS, never a compatibility value presented as the installed macOS.
hypha::operating_system::Description operatingSystem()
{
   #if JUCE_MAC
    return hypha::operating_system::describe ({ systemControlText ("kern.osproductversion"),
                                                 systemControlText ("kern.osproductversioncompat"),
                                                 systemControlText ("kern.osversion") });
   #else
    return { juce::SystemStats::getOperatingSystemName().toStdString(), {} };
   #endif
}
}

bool KirinHyphaEditor::informationBlockedByBlind() const
{
    return isPost && (processorRef.liveBlindStatus().trial.active
        || processorRef.referenceAuditionSnapshot().blindPhase
        != hypha::reference_audition::BlindPhase::inactive
        || (processorRef.localBlindProductSupported()
            && hypha::local_blind_ui::blocksDisclosure (processorRef.localBlindProductView())));
}

void KirinHyphaEditor::openProductFeedback()
{
    const bool japanese = hypha::i18n::current() == hypha::i18n::Language::japanese;
    if (! hypha::feedback_link::available (informationBlockedByBlind()))
        return;
    const auto system = operatingSystem();
    // JUCE recognizes hosts, but does not report a verified installed host version.
    const juce::PluginHostType host;
    const std::string_view daw = host.type != juce::PluginHostType::UnknownHost
        ? std::string_view (host.getHostDescription()) : std::string_view {};
    const auto os = system.note.empty() ? system.line.substr (0, system.line.find (" (")) : std::string {};
    const auto destination = hypha::feedback_link::url (
        japanese, { JucePlugin_VersionString, os, daw, hypha::plugin_format::name (processorRef.wrapperType) });
    if (! juce::URL (toString (destination)).launchInDefaultBrowser())
        showRefusal ("Browser not opened. Check default browser");
    else feedbackStrip.faults.resolved (hypha::fault::Id::browser);
}

void KirinHyphaEditor::addOsTrialMenuItem (juce::PopupMenu& menu, bool osOwned,
                                              OsTrialMenuPlace place) const
{
    if (update::osTrialMenuAvailable (osOwned, informationBlockedByBlind()))
        menu.addItem (osTrialMenuFirst + static_cast<int> (place),
                      toString (update::osTrialMenuLabel (hypha::i18n::current() == hypha::i18n::Language::japanese)));
}

bool KirinHyphaEditor::handleOsTrialMenu (int result)
{
    if (result < osTrialMenuFirst || result >= osTrialMenuFirst + static_cast<int> (OsTrialMenuPlace::count))
        return false;
    // The menu may have been open when Blind started or entitlement changed.
    if (informationBlockedByBlind()) return true;
    processorRef.refreshLicenseForUserAction();
    if (update::osTrialMenuAvailable (processorRef.licenseIsOs(), informationBlockedByBlind()))
        handleInformationMenu (static_cast<int> (update::osTrialAction (
            hypha::i18n::current() == hypha::i18n::Language::japanese)));
    return true;
}

void KirinHyphaEditor::showInformationMenu()
{
    // UI actions only. In particular, opening this menu never performs a release check.
    if (informationBlockedByBlind())
    {
        showRefusal ("Hypha information is available after Blind Compare");
        return;
    }
    const auto options = juce::PopupMenu::Options()
        .withTargetComponent (observatoryView.informationAnchor())
        .withDeletionCheck (*this).withMinimumWidth (360)
        .withMaximumNumColumns (1).withStandardItemHeight (26);
    juce::Component::SafePointer<KirinHyphaEditor> safeThis (this);
    informationMenu().showMenuAsync (options, [safeThis] (int result)
    {
        if (safeThis != nullptr) safeThis->handleInformationMenu (result);
    });
}

// The information menu, every level (built apart from showing it, so a test reads what is offered).
juce::PopupMenu KirinHyphaEditor::informationMenu()
{
    juce::PopupMenu menu;
    menu.setLookAndFeel (&pairMenuLookAndFeel());
    menu.addSectionHeader (juce::String ("Hypha ") + (isPost ? "POST" : "PRE"));
    menu.addItem (1, juce::String ("Loaded v") + JucePlugin_VersionString, false);
    const auto system = operatingSystem();
    menu.addItem (2, juce::String (hypha::plugin_format::name (processorRef.wrapperType)) + " / "
                      + toString (system.line), false);
    if (! system.note.empty())
        menu.addItem (4, toString (system.note), false);
    menu.addItem (3, juce::String ("Source ") + HYPHA_SOURCE_ID + " / "
                      + HYPHA_SOURCE_STATE, false);
    if (isPost)
    {
        // Read as the menu opens; a reading that is not measured states its reason instead.
        menu.addSectionHeader ("PRE to POST chain");
        int chainLine = 700;
        for (const auto& line : hypha::chain_timing::lines (processorRef.chainTimingView()))
            menu.addItem (chainLine++, line, false);
        menu.addItem (chainLine, "Elapsed time between PRE and POST, not CPU usage", false);
        menu.addItem (chainFooterMenuAction, "Show in the footer", true,
                      hypha::ChainTimingFooterPreference::shared().isEnabled());
    }
    addUpdateCheckMenu (menu);
    addWatchRequestMenu (menu);
   #if JUCE_DEBUG
    juce::PopupMenu validation;
    int diagnosticId = 1000;
    for (const auto& fact : processorRef.localValidationFacts())
        validation.addItem (diagnosticId++, fact, false);
    menu.addSubMenu ("Validation facts (read-only)", validation);
    if (isPost)
    {
        menu.addSectionHeader ("Local Blind host validation");
        menu.addItem (pdcValidationAction, "Capture one exact 4 s PRE/POST range",
                      processorRef.activelyProcessingPlayback());
    }
   #endif
    menu.addSeparator();
    const auto add = [&] (update::Action action, const juce::String& text)
    { menu.addItem (static_cast<int> (action), text); };
    // Both official languages stay on offer whatever the screen language (INV-S40).
    add (update::Action::downloadsEnglish, "Update information and downloads (English)");
    add (update::Action::downloadsJapanese, juce::String::fromUTF8 ("更新情報とダウンロード（日本語）"));
    add (update::Action::changes, "Release notes");
    juce::PopupMenu copy;
    copy.addItem (static_cast<int> (update::Action::copyEnglish), "Downloads (English)");
    copy.addItem (static_cast<int> (update::Action::copyJapanese), "Downloads (Japanese)");
    copy.addItem (static_cast<int> (update::Action::copyChanges), "Release notes");
    menu.addSubMenu ("Copy official URL", copy);
    menu.addSeparator();
    menu.addSectionHeader ("Updating PRE and POST together");
    menu.addItem (5, "Save work, close the DAW, then install both", false);
    menu.addItem (6, "Restart / rescan; check both loaded versions", false);
    return menu;
}

void KirinHyphaEditor::handleInformationMenu (int result)
{
    if (result == 0) return;
    if (handleUpdateCheckMenu (result) || handleWatchRequestMenu (result)) return;
    if (result == 11)
    {
        const bool enabled = ! processorRef.hybridVuOnRecordPreference();
        processorRef.setHybridVuOnRecordPreference (enabled);
        if (observatoryView.setHybridVuOnRecordEnabled (enabled))
            resized();
        return;
    }
    if (result == 12)
    {
        if (observatoryView.dismissHybridVuForCurrentRecording()) resized();
        return;
    }
    if (result == chainFooterMenuAction)
    {
        auto& preference = hypha::ChainTimingFooterPreference::shared();
        if (! preference.setEnabled (! preference.isEnabled()))
            showToast ("Footer chain time changed for this session only");
        else feedbackStrip.faults.resolved ({ hypha::fault::Id::settings, hypha::fault::Operation::chainTime });
        updatePost(); // show or clear it now, not on the next tick
        return;
    }
    if (result == jungleModeMenuAction)
    {
        requestJungleChoice (! observatoryView.jungleAppearanceEnabled());
        return;
    }
   #if JUCE_DEBUG
    if (result == pdcValidationAction)
    {
        if (processorRef.startLocalBlindPdcValidation())
            showToast ("Capture scheduled; keep playback running for 5 seconds");
        else
            showRefusal ("Capture not scheduled; reopen Validation facts for the exact reason");
        return;
    }
   #endif
    const bool busy = informationBlockedByBlind();
    const auto outcome = update::dispatch (static_cast<update::Action> (result), busy,
        [] (std::string_view destination)
        { return juce::URL (toString (destination)).launchInDefaultBrowser(); },
        [] (std::string_view destination)
        { juce::SystemClipboard::copyTextToClipboard (toString (destination)); });
    if (outcome == update::Outcome::hoverHelpRequested)
        handleCandidateMenu (10, {});
    else if (outcome == update::Outcome::blocked)
        showRefusal ("Available after Blind Compare");
    else if (outcome == update::Outcome::openFailed)
    {
        const auto fallback = update::copyAction (static_cast<update::Action> (result));
        if (fallback == update::Action::none)
        {
            showRefusal ("Browser not opened. Check default browser");
            return;
        }
        // A readable, user-action error even at 300x200; do not truncate it into the footer.
        showRefusal ("Could not open the browser");
        juce::PopupMenu failure;
        failure.setLookAndFeel (&pairMenuLookAndFeel());
        failure.addSectionHeader ("Could not open the browser");
        failure.addItem (static_cast<int> (fallback), "Copy official URL");
        const juce::Component::SafePointer<KirinHyphaEditor> safe (this);
        failure.showMenuAsync (juce::PopupMenu::Options()
            .withTargetComponent (observatoryView.informationAnchor())
            .withDeletionCheck (*this).withMinimumWidth (300).withStandardItemHeight (28),
            [safe] (int selected)
            { if (safe != nullptr) safe->handleInformationMenu (selected); });
    }
    else if (outcome == update::Outcome::opened)
        feedbackStrip.faults.resolved (hypha::fault::Id::browser);
    else if (outcome == update::Outcome::copied)
        showToast ("Official URL copied");
}
