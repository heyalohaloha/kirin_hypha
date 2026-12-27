// Included only by PluginEditorOperations.cpp, inside its anonymous namespace, after the menu ids.
// 一覧の上の 1 文。選ぶのは DAW の設定の値なので、DAW の画面の名で言う。
const char* sameAsDawBufferLine()
{
    juce::PluginHostType host;
    host.type = hypha::measure_face::deviceBufferHost();
    if (host.isProTools()) return "Choose the H/W Buffer Size set in Pro Tools.";
    if (host.isCubase()) return "Choose the buffer size set in Cubase's Studio Setup.";
    if (host.isStudioOne()) return "Choose the Device Buffer Size set in Studio Pro.";
    if (host.isSonar()) return "Choose the buffer size set in Sonar/Cakewalk's Driver Settings.";
    if (host.isAbletonLive()) return "Choose the buffer size set in Live's Audio settings.";
    if (host.isBitwigStudio()) return "Choose the Block size set in Bitwig Studio.";
    if (host.isLogic()) return "Choose the I/O Buffer Size set in Logic Pro.";
    if (host.isReaper()) return "Choose the buffer size set in REAPER's audio device settings.";
    return "Choose the buffer size set in the DAW audio settings.";
}

// The device-buffer sizes: MENU's submenu, and the list AUTO / SIGNAL's own button opens.
juce::PopupMenu deviceBufferSizes (const KirinHyphaProcessorBase::DeviceBufferMenu& device)
{
    juce::PopupMenu sizes;
    // 届いている大きさは DAW の設定と違うことがあるので、印も並べ替えも付けない。
    // 見出しの小さい字でなく、行の大きさの 1 文（押せない行）で言う。
    sizes.addItem (-1, hypha::i18n::tr (sameAsDawBufferLine()), false, false);
    for (size_t i = 0; i < device.offered.size(); ++i)
        if (const auto f = device.offered[i]; f != 0)
            sizes.addItem (deviceBufferOfferedFirst + static_cast<int> (i), juce::String (f), true, f == device.confirmed);
    if (device.remembered != device.confirmed && hypha::signal_product::confirmed_buffer::accepts (device.offered, device.remembered))
        sizes.addItem (deviceBufferLastChoiceAction,
                       hypha::i18n::tr ("Confirm the last choice") + ": " + juce::String (device.remembered));
    for (size_t i = 0; i < confirmedChoices.size(); ++i)
        sizes.addItem (deviceBufferMenuFirst + static_cast<int> (i), juce::String (confirmedChoices[i]),
                       true, confirmedChoices[i] == device.confirmed);
    return sizes;
}
