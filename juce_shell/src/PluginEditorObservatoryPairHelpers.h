namespace
{
juce::String observatoryPairText (bool isPost, int status, const juce::String& name)
{
    if (! isPost) return name.isNotEmpty() ? "SOURCE " + name : juce::String ("SOURCE");
    if (status == KIRIN_PAIR_STATUS_PAIRED)
        return name == "PRE" || name.startsWith ("PRE ") ? name
            : name.isNotEmpty() ? "PAIR " + name : juce::String (juce::CharPointer_UTF8 ("PAIR ●"));
    if (status == KIRIN_PAIR_STATUS_WAITING) return juce::CharPointer_UTF8 ("PAIR ◌");
    return juce::CharPointer_UTF8 ("PAIR —");
}

juce::Colour observatoryPairColour (bool isPost, int status)
{
    if (! isPost) return hypha::COL_SPECTRUM_POST;
    if (status == KIRIN_PAIR_STATUS_PAIRED) return COL_LED_BLUE;
    if (status == KIRIN_PAIR_STATUS_WAITING) return hypha::COL_FLORA;
    return COL_MUTED;
}

hypha::observatory::ConnectionState observatoryConnectionState (bool isPost, int status)
{
    if (! isPost) return hypha::observatory::ConnectionState::source;
    if (status == KIRIN_PAIR_STATUS_PAIRED)
        return hypha::observatory::ConnectionState::paired;
    if (status == KIRIN_PAIR_STATUS_WAITING)
        return hypha::observatory::ConnectionState::waiting;
    return hypha::observatory::ConnectionState::unpaired;
}
}
