// Included at file scope by PluginEditorReference.cpp: the product information menu.
void KirinHyphaEditor::showReferenceInformationMenu()
{
    if (informationBlockedByBlind()) return;
    using Action = hypha::update_information::Action;
    juce::PopupMenu menu;
    menu.setLookAndFeel (&pairMenuLookAndFeel());
    menu.addSectionHeader ("Kirin OS / Product, trial and purchase");
    menu.addItem (static_cast<int> (Action::osEnglish), "About Kirin OS (English)");
    menu.addItem (static_cast<int> (Action::osJapanese),
                  juce::String::fromUTF8 ("Kirin OSについて（日本語）"));
    menu.addItem (static_cast<int> (Action::referralEnglish), "Get a referral code (English)");
    menu.addItem (static_cast<int> (Action::referralJapanese),
                  juce::String::fromUTF8 ("紹介コードを受け取る"));
    menu.addSeparator();
    menu.addItem (static_cast<int> (Action::copyOsEnglish), "Copy official URL (English)");
    menu.addItem (static_cast<int> (Action::copyOsJapanese), "Copy official URL (Japanese)");
    if (appearanceSnapshot.activationSeen)
    {
        menu.addSeparator();
        menu.addSectionHeader ("Display");
        menu.addItem (jungleModeMenuAction, "Jungle Mode", true,
                      observatoryView.jungleAppearanceEnabled());
    }
    const juce::Component::SafePointer<KirinHyphaEditor> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&referenceAccessView)
        .withDeletionCheck (*this).withMinimumWidth (360).withStandardItemHeight (28),
        [safe] (int selected) { if (safe != nullptr) safe->handleInformationMenu (selected); });
}
