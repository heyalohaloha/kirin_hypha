// Included only by MeasurePlanControlsLayout.h, inside HyphaObservatoryView.
public:
    // A DAW that cannot report its device buffer: while the reason on screen is that buffer and the
    // MENU's choice can be made now, AUTO and SIGNAL ask for it on their own main button.
    std::function<bool()> deviceBufferUnchosen;                  // the MENU offers it and nothing is confirmed
    std::function<void (juce::Component&)> onChooseDeviceBuffer; // opens the MENU's list at that button
    bool deviceBufferAsked() const
    {
        return deviceBufferWanted && measurePanelVisible() && ! measureDisclosureBlocked && ! measurement.active()
            && measure_face::deviceBufferBlock (measureCopyCode (measureBlockCode()));
    }
private:
    bool deviceBufferWanted = false;
    double deviceBufferPolledMs = 0;
    juce::String deviceBufferPolledCode;
    // The answer costs a host and book read: asked only while a buffer reason shows, and at most
    // twice a second unless that reason changed.
    void pollDeviceBuffer()
    {
        const auto code = measureBlockCode();
        const bool candidate = role == Role::post && deviceBufferUnchosen && measure_face::deviceBufferBlock (code);
        const auto now = juce::Time::getMillisecondCounterHiRes();
        bool wanted = candidate && deviceBufferWanted;
        if (! candidate) deviceBufferPolledCode.clear();
        else if (code != deviceBufferPolledCode || now - deviceBufferPolledMs >= 500.0)
        {
            deviceBufferPolledCode = code;
            deviceBufferPolledMs = now;
            wanted = deviceBufferUnchosen();
        }
        if (wanted == deviceBufferWanted) return;
        deviceBufferWanted = wanted;
        layoutSignalActions (bodyArea, ! measureDisclosureBlocked);
        repaint (bodyArea);
    }
    bool openDeviceBufferChoice (juce::Button& button)
    {
        if (! deviceBufferAsked()) return false;
        if (button.isVisible() && button.isEnabled() && onChooseDeviceBuffer) onChooseDeviceBuffer (button);
        return true;
    }
public:
