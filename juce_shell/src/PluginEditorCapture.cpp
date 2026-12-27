#include "PluginEditor.h"

#include "HyphaCaptureHistoryPainter.h"
#include "HyphaCapturePngFile.h"
#include "HyphaSurfaceMaterial.h"

namespace
{
const char* captureDomainName (hypha::observatory::Domain domain)
{
    switch (domain)
    {
        case hypha::observatory::Domain::level:     return "LEVEL";
        case hypha::observatory::Domain::time:      return "TIME";
        case hypha::observatory::Domain::frequency: return "FREQ";
        case hypha::observatory::Domain::space:     return "SPACE";
        case hypha::observatory::Domain::measure:   return "MEASURE";
        case hypha::observatory::Domain::reference: return "REF";
    }
    return "LEVEL";
}

juce::String captureDomainId (hypha::observatory::Domain domain)
{
    switch (domain)
    {
        case hypha::observatory::Domain::level:     return "level";
        case hypha::observatory::Domain::time:      return "time";
        case hypha::observatory::Domain::frequency: return "frequency";
        case hypha::observatory::Domain::space:     return "space";
        case hypha::observatory::Domain::measure:   return "measure";
        case hypha::observatory::Domain::reference: return "reference";
    }
    return "level";
}

#if ! KIRIN_HYPHA_PRE_DISPLAY
void setAnalysisPresentationContext (juce::Component& component,
                                     hypha::presentation::Context context)
{
    if (auto* spectrum = dynamic_cast<hypha::SpectrumComponent*> (&component))
        spectrum->setPresentationContext (context);
    else if (auto* perceptual = dynamic_cast<hypha::PerceptualComponent*> (&component))
        perceptual->setPresentationContext (context);
    else if (auto* absolute = dynamic_cast<hypha::AbsoluteComponent*> (&component))
        absolute->setPresentationContext (context);
    else if (auto* attack = dynamic_cast<hypha::AttackComponent*> (&component))
        attack->setPresentationContext (context);
}
#endif
}

void KirinHyphaEditor::beginObservatoryCapture()
{
    processorRef.refreshLicenseForUserAction();
    const bool osOwned = processorRef.licenseIsOs();
    bool guideAvailable = false;
    const auto metadata = availableCaptureMetadata().normalized();
    juce::PopupMenu menu;
    menu.setLookAndFeel (&pairMenuLookAndFeel());
    menu.addSectionHeader ("Capture format");
    menu.addItem (1, "1200 x 630  Landscape");
    menu.addItem (2, "1080 x 1080  Square");
    menu.addItem (3, "1080 x 1350  Portrait");
#if KIRIN_HYPHA_GUIDE_TRANSPORT
    guideAvailable = processorRef.guidePresentationSnapshot().guideAvailable;
    const auto workReference = processorRef.connectedWorkReference();
    if (isPost && osOwned && workReference.valid()
        && workReference.targetRole == hypha::pre_display::GuideTargetRole::post)
    {
        juce::PopupMenu attachmentMenu;
        attachmentMenu.addItem (21, "1200 x 630  Landscape");
        attachmentMenu.addItem (22, "1080 x 1080  Square");
        attachmentMenu.addItem (23, "1080 x 1350  Portrait");
        const auto title = workReference.displayTitle.isNotEmpty()
            ? workReference.displayTitle.substring (0, 36) : juce::String ("Connected Work");
        menu.addSubMenu ("Attach to Work - " + title, attachmentMenu);
    }
    else if (isPost && osOwned)
        menu.addItem (20, "Attach to Work - connect from Kirin OS", false, false);
    else if (isPost)
    {
        menu.addItem (20, "Attach to Work - Kirin OS required", false, false);
        addOsTrialMenuItem (menu, osOwned, OsTrialMenuPlace::attach);
    }
#endif
    menu.addSeparator();
    menu.addSectionHeader ("Privacy - private by default");
    // A greyed choice names what is missing.
    menu.addItem (10, ! osOwned ? "Include OS Guide: Kirin OS required"
                      : guideAvailable ? "Include OS Guide" : "Include OS Guide: no guide shown",
                  osOwned && guideAvailable, osOwned && guideAvailable && capturePrivacy.includeGuide);
    addOsTrialMenuItem (menu, osOwned, OsTrialMenuPlace::guide);
    menu.addItem (11, metadata.preName.isNotEmpty() ? "Include PRE name" : "Include PRE name: no PRE name",
                  metadata.preName.isNotEmpty(), capturePrivacy.includePreName);
    menu.addItem (12, metadata.postName.isNotEmpty() ? "Include POST name" : "Include POST name: no POST name",
                  metadata.postName.isNotEmpty(), capturePrivacy.includePostName);
    menu.addItem (13, metadata.projectName.isNotEmpty() ? "Include project name" : "Include project name: the DAW gives none",
                  metadata.projectName.isNotEmpty(), capturePrivacy.includeProjectName);
    const auto options = juce::PopupMenu::Options()
        .withTargetComponent (&observatoryView)
        .withDeletionCheck (*this)
        .withMinimumWidth (220);
    juce::Component::SafePointer<KirinHyphaEditor> safeThis (this);
    menu.showMenuAsync (options, [safeThis
       #if KIRIN_HYPHA_GUIDE_TRANSPORT
        , workReference
       #endif
    ] (int result)
    {
        if (safeThis == nullptr || result == 0)
            return;
        if (safeThis->handleOsTrialMenu (result)) return;
        if (result == 1) safeThis->chooseObservatoryCapture (1'200, 630);
        else if (result == 2) safeThis->chooseObservatoryCapture (1'080, 1'080);
        else if (result == 3) safeThis->chooseObservatoryCapture (1'080, 1'350);
#if KIRIN_HYPHA_GUIDE_TRANSPORT
        else if (result == 21) safeThis->attachObservatoryCapture (1'200, 630, workReference);
        else if (result == 22) safeThis->attachObservatoryCapture (1'080, 1'080, workReference);
        else if (result == 23) safeThis->attachObservatoryCapture (1'080, 1'350, workReference);
#endif
        else if (result == 10)
        {
            safeThis->capturePrivacy.includeGuide = ! safeThis->capturePrivacy.includeGuide;
            safeThis->showToast (safeThis->capturePrivacy.includeGuide
                ? "OS Guide will be included" : "OS Guide will stay private");
        }
        else if (result == 11)
        {
            safeThis->capturePrivacy.includePreName =
                ! safeThis->capturePrivacy.includePreName;
            safeThis->showToast (safeThis->capturePrivacy.includePreName
                ? "PRE name will be included" : "PRE name will stay private");
        }
        else if (result == 12)
        {
            safeThis->capturePrivacy.includePostName =
                ! safeThis->capturePrivacy.includePostName;
            safeThis->showToast (safeThis->capturePrivacy.includePostName
                ? "POST name will be included" : "POST name will stay private");
        }
        else if (result == 13)
        {
            safeThis->capturePrivacy.includeProjectName =
                ! safeThis->capturePrivacy.includeProjectName;
            safeThis->showToast (safeThis->capturePrivacy.includeProjectName
                ? "Project name will be included" : "Project name will stay private");
        }
    });
}

hypha::capture::DisplayMetadata KirinHyphaEditor::availableCaptureMetadata() const
{
    hypha::capture::DisplayMetadata metadata;
    metadata.preName = isPost ? processorRef.pairName() : processorRef.preName();
    metadata.postName = isPost ? processorRef.hostTrackName() : juce::String {};
   #if KIRIN_HYPHA_GUIDE_TRANSPORT
    metadata.projectName = processorRef.connectedWorkTitle();
   #endif
    return metadata;
}

hypha::capture::Snapshot KirinHyphaEditor::freezeObservatoryCapture (int width, int height)
{
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    // Retained lines/labels remain local presentation; never label them as a new capture.
    if (externalAnalysisBodyShowing() && (analysisOwnerReadBusy || analysisLineReadBusy
        || (analysisLastPresentedSource.valid() && !analysisLastPresentedSource.same (processorRef.analysisPresentationSource()))))
        return {};
   #endif
    if (observatoryView.measureLiveSelected() && (soundPresentationBusy
        || (soundLastPresentedSource.valid() && !soundLastPresentedSource.same (processorRef.analysisPresentationSource())))) return {};
    if (observatoryView.spacePresentationBusyForCapture() || observatoryView.sessionPresentationBusyForCapture()) return {};
    // This function is the single Capture read boundary. Every displayed shell fact and external
    // analysis surface is rendered synchronously on the message thread before the asynchronous
    // save panel opens. Later UI/timer updates cannot alter the owned image in this snapshot.
    const auto now = juce::Time::getCurrentTime();
    observatoryView.advanceTimePresentation (juce::Time::getMillisecondCounterHiRes());
    hypha::capture::Snapshot snapshot;
    snapshot.domain = observatoryView.domain();
    snapshot.target = observatoryView.target();
    snapshot.capturedAt = now.formatted ("%Y-%m-%d %H:%M:%S");
    snapshot.filenameStamp = now.formatted ("%Y%m%d-%H%M%S");
    snapshot.capturedAtMs = now.toMilliseconds();
    snapshot.pixelWidth = width;
    snapshot.pixelHeight = height;
    snapshot.stamp = observatoryView.capturePresentationStamp();
   #if KIRIN_HYPHA_GUIDE_TRANSPORT
    const bool includeOsGuide = processorRef.licenseIsOs()
        && processorRef.guidePresentationSnapshot().guideAvailable
        && capturePrivacy.includeGuide;
   #else
    const bool includeOsGuide = false;
   #endif
    const auto metadata = availableCaptureMetadata().applying (capturePrivacy);
    snapshot.image = observatoryView.createCaptureImage (
        width, height, includeOsGuide, snapshot.capturedAt,
        JucePlugin_VersionString, metadata);
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    juce::Component* external = nullptr;
    if (externalAnalysisBodyShowing())
    {
        if (analysisPage == AnalysisPage::spectrum)
            external = &spectrumView;
        else if (analysisPage == AnalysisPage::perceptual)
            external = sharpnessUsesAbsolute ? static_cast<juce::Component*> (&absoluteView)
                                             : static_cast<juce::Component*> (&perceptualView);
        else if (analysisPage == AnalysisPage::absolute)
            external = &absoluteView;
        else if (hypha::analysis_navigation::drumEntryInRelease && analysisPage == AnalysisPage::attack)
        {
            external = &attackView;
            attackView.advanceCapturePresentationAt (juce::Time::getMillisecondCounterHiRes());
            snapshot.stamp = attackView.capturePresentationStamp();
        }
    }
    if (external != nullptr && ! external->getLocalBounds().isEmpty())
    {
        const auto body = observatoryView.captureBodyBounds (
            width, height, includeOsGuide);
        const auto originalBounds = external->getBounds();
        const auto logicalCaptureWidth = juce::roundToInt (
            (float) width / hypha::observatory::captureRenderScale);
        const auto logicalCaptureHeight = juce::roundToInt (
            (float) height / hypha::observatory::captureRenderScale);
        const auto captureContext = hypha::presentation::forOutput (
            logicalCaptureWidth, logicalCaptureHeight,
            hypha::presentation::OutputTarget::capture);
        setAnalysisPresentationContext (*external, captureContext);
        external->setSize (
            juce::roundToInt ((float) body.getWidth()
                              / hypha::observatory::captureRenderScale),
            juce::roundToInt ((float) body.getHeight()
                              / hypha::observatory::captureRenderScale));
        juce::Image analysis;
        {
            const hypha::key_light::CoordinateScope light (*external, captureContext,
                { (float) body.getX() / hypha::observatory::captureRenderScale,
                  (float) body.getY() / hypha::observatory::captureRenderScale });
            analysis = external->createComponentSnapshot (
                external->getLocalBounds(), true, hypha::observatory::captureRenderScale);
        }
        external->setBounds (originalBounds);
        setAnalysisPresentationContext (*external, logicalPresentationContext());
        juce::Graphics graphics (snapshot.image);
        hypha::surface_material::paintPanel (graphics, body.toFloat(), 1.0f);
        graphics.drawImage (analysis, body.getX(), body.getY(), body.getWidth(), body.getHeight(),
                            0, 0, analysis.getWidth(), analysis.getHeight(), false);
    }
   #endif
    return snapshot;
}

#if KIRIN_HYPHA_GUIDE_TRANSPORT
void KirinHyphaEditor::attachObservatoryCapture (
    int width, int height, const hypha::pre_display::WorkReference& expectedWork)
{
    const auto snapshot = freezeObservatoryCapture (width, height);
    if (! snapshot.complete())
    {
        showRefusal ("Image not ready. MENU: Save measurement image (PNG only).");
        return;
    }
    juce::MemoryBlock pngBytes;
    juce::MemoryOutputStream stream (pngBytes, false);
    if (! juce::PNGImageFormat().writeImageToStream (snapshot.image, stream))
    {
        showRefusal ("Image not ready. MENU: Save measurement image (PNG only).");
        return;
    }
    stream.flush();
    juce::MemoryBlock clean;
    if (! hypha::capture::stripCaptureMetadata (pngBytes.getData(), pngBytes.getSize(), clean))
    {
        showRefusal ("Image not ready. MENU: Save measurement image (PNG only).");
        return;
    }
    hypha::capture::WorkAttachmentDescriptor descriptor;
    descriptor.pixelWidth = snapshot.pixelWidth;
    descriptor.pixelHeight = snapshot.pixelHeight;
    descriptor.domain = captureDomainId (snapshot.domain);
    descriptor.observationTarget = snapshot.target
        == hypha::observatory::ObservationTarget::delta ? "delta" : "absolute";
    descriptor.capturedAtMs = snapshot.capturedAtMs;
    descriptor.v1MeaningPreserved = ! snapshot.stamp.requiresTypedMetadata;
    const auto submitted = processorRef.attachCaptureToWork (
        expectedWork, std::move (clean), std::move (descriptor));
    if (submitted == hypha::capture::WorkAttachmentSubmit::accepted)
        showToast ("Sending Capture to Work");
    else if (submitted == hypha::capture::WorkAttachmentSubmit::busy)
        showRefusal ("Another Work attachment is still in progress");
    else if (submitted == hypha::capture::WorkAttachmentSubmit::invalidReference)
        showRefusal (processorRef.licenseIsOs()
            ? "Work connection changed. Not attached; save from MENU."
            : "Kirin OS is required to attach Capture to Work");
    else if (submitted == hypha::capture::WorkAttachmentSubmit::unsupportedPresentation)
    {
        showRefusal ("Work cannot preserve this observation; save the local PNG instead");
        saveFrozenObservatoryCapture (snapshot);
    }
    else
        showRefusal ("Image not ready. MENU: Save measurement image (PNG only).");
}
#endif

void KirinHyphaEditor::chooseObservatoryCapture (int width, int height)
{
    saveFrozenObservatoryCapture (freezeObservatoryCapture (width, height));
}

void KirinHyphaEditor::saveFrozenObservatoryCapture (hypha::capture::Snapshot snapshot)
{
    if (! snapshot.complete())
    {
        showRefusal ("Image not ready. MENU: Save measurement image (PNG only).");
        return;
    }

    const auto role = isPost ? juce::String ("POST") : juce::String ("PRE");
    const auto target = snapshot.target
        == hypha::observatory::ObservationTarget::delta ? juce::String ("DELTA") : role;
    const auto filename = "Hypha-" + role + "-" + captureDomainName (snapshot.domain)
                        + "-" + target + "-" + snapshot.filenameStamp + "-"
                        + juce::String (snapshot.pixelWidth) + "x"
                        + juce::String (snapshot.pixelHeight) + ".png";
    const auto initial = juce::File::getSpecialLocation (juce::File::userPicturesDirectory)
                             .getChildFile (filename);
    captureChooser = std::make_unique<juce::FileChooser> (
        "Save Hypha capture", initial, "*.png", true);
    const auto chooserFlags = juce::FileBrowserComponent::saveMode
                            | juce::FileBrowserComponent::canSelectFiles
                            | juce::FileBrowserComponent::warnAboutOverwriting;
    juce::Component::SafePointer<KirinHyphaEditor> safeThis (this);
    captureChooser->launchAsync (
        chooserFlags, [safeThis, image = snapshot.image] (const juce::FileChooser& chooser)
    {
        if (safeThis == nullptr)
            return;
        const auto outputFile = chooser.getResult();
        if (outputFile == juce::File {})
        {
            safeThis->captureChooser.reset();
            return;
        }

        const auto saved = hypha::capture::writePng (image, outputFile);
        safeThis->captureChooser.reset();
        using hypha::capture::PngSave;
        switch (saved)
        {
            case PngSave::saved: safeThis->showToast ("Capture saved"); break;
            case PngSave::notMade:
                safeThis->showRefusal ("Image not ready. MENU: Save measurement image (PNG only)."); break;
            case PngSave::folderLocked:
                safeThis->showRefusal ("Folder unavailable. Save again to another folder."); break;
            case PngSave::notReplaced:
                safeThis->showRefusal ("File not replaced. Save again with another name."); break;
            case PngSave::notWritten:
            case PngSave::retired:
                safeThis->showRefusal ("Image not saved. Save again to another folder."); break;
        }
    });
}
