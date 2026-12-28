#include "PluginEditor.h"
#include "HyphaComparisonNotices.h"
#include "HyphaUnavailableReason.h"

// What each command does: the same request a click makes, never a click on a hidden button and never
// the processor directly, so a key cannot do what the button would have refused.
using hypha::shortcuts::Command;
using hypha::observatory::Domain;
using hypha::observatory::ObservationTarget;

void KirinHyphaEditor::performShortcut (Command command)
{
    switch (command)
    {
        case Command::toggleKeys:     toggleKeysList(); return;
        case Command::closeKeys:      closeKeysList(); return;
        case Command::showLevel:      requestObservatoryDomain (Domain::level); return;
        case Command::showTime:       requestObservatoryDomain (Domain::time); return;
        case Command::showFrequency:  requestObservatoryDomain (Domain::frequency); return;
        case Command::showSpace:      requestObservatoryDomain (Domain::space); return;
        case Command::showMeasure:    requestObservatoryDomain (Domain::measure); return;
        case Command::showReference:  requestObservatoryDomain (Domain::reference); return;
        case Command::showAbsolute:
        case Command::showDelta:
            if (! observatoryView.capabilities().targetSelectable) showActionRefusal (observatoryView.capabilities().help);
            else requestObservationTarget (command == Command::showDelta ? ObservationTarget::delta : ObservationTarget::absolute);
            return;
        case Command::toggleHybridVu:
            if (processorRef.surroundMeasurementOnly()) showActionRefusal ("This view uses mono or stereo. In the DAW, insert Hypha on a track with the same mono or stereo input and output.");
            else observatoryView.requestHybridVuToggle();
            return;
        case Command::clearPeakClip:      requestPeakClipClear(); return;
        case Command::resetMeterSession:  requestMeterSessionReset(); return;
        default: break;
    }
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    performComparisonShortcut (command);
   #endif
}

#if ! KIRIN_HYPHA_PRE_DISPLAY
void KirinHyphaEditor::performComparisonShortcut (Command command)
{
    switch (command)
    {
        case Command::startListen:
            if (shortcutContext().listen) showActionNotice ("LISTEN is on");
            else if (const auto* reason = liveCompareEntryRefusal (false); *reason != 0)
                showActionRefusal (reason);
            else requestListenStart();
            break;
        case Command::listenPre:     requestListenSelect (true); break;
        case Command::listenPost:    requestListenSelect (false); break;
        case Command::matchListen:   requestListenMatch(); break;
        case Command::chooseFollow:  requestListenAutoMenu(); break;
        case Command::endListen:     requestListenEnd(); break;
        case Command::startBlind:
            // E is global. A covered REF page must not receive it, even with DETAILS already open.
            if (observatoryDomain == Domain::reference && ! referenceView.referenceInputPresented())
            {
                const auto reason = hypha::unavailable::reasonAt (&referenceView.footerStatusStrip());
                showActionRefusal (reason.isNotEmpty() ? reason : juce::String ("Choose a Version in V"));
            }
            else requestBlindStart();
            break;
        case Command::blindSourceOne: requestBlindSource (1); break;
        case Command::blindSourceTwo: requestBlindSource (2); break;
        case Command::revealBlind:    requestBlindReveal(); break;
        case Command::endBlind:       requestBlindEnd(); break;
        case Command::referenceA:     showActionRefusal (referenceView.requestRole (0)); break;
        case Command::referenceB:     showActionRefusal (referenceView.requestRole (3)); break;
        case Command::referenceC:     showActionRefusal (referenceView.requestRole (2)); break;
        case Command::referenceV:     showActionRefusal (referenceView.requestRole (1)); break;
        case Command::endReference:   showActionRefusal (referenceView.requestRole (0)); break;
        case Command::matchReference: showActionRefusal (referenceView.requestCheckMatch()); break;
        case Command::previousSong:    showActionRefusal (referenceView.stepSong (-1)); break;
        case Command::nextSong:        showActionRefusal (referenceView.stepSong (1)); break;
        case Command::previousVersion: showActionRefusal (referenceView.stepVersion (-1)); break;
        case Command::nextVersion:     showActionRefusal (referenceView.stepVersion (1)); break;
        case Command::previousTab:     showActionRefusal (referenceView.stepTab (-1)); break;
        case Command::nextTab:         showActionRefusal (referenceView.stepTab (1)); break;
        case Command::previousCue:     showActionRefusal (referenceView.stepCue (-1)); break;
        case Command::nextCue:         showActionRefusal (referenceView.stepCue (1)); break;
        case Command::previousSet:     showActionRefusal (referenceView.stepSet (-1)); break;
        case Command::nextSet:         showActionRefusal (referenceView.stepSet (1)); break;
        case Command::previousTimePage: stepTimePage (-1); break;
        case Command::nextTimePage:     stepTimePage (1); break;
        case Command::returnNormalLevel:
        {
            // RETURN is offered only while POST is held down and LISTEN has ended (View::layoutHeldAttenuation).
            const auto& footer = observatoryView.liveCompareFooter();
            if (footer.postHeldTenthsDb >= 0) showActionNotice ("POST is at its normal level");
            else if (footer.finishing) showActionNotice ("Ended; POST back to normal within 0.5 s");
            else if (footer.active) showActionRefusal (hypha::comparison_ui::endThenRetry);
            else requestNormalLevelReturn();
            break;
        }
        case Command::startCandidateCompare:
        {
            // The same two menus as the A/B button: PRE2, then the placement. The key never starts A/B.
            const auto context = shortcutContext();
            if (context.candidateCompareActive) showActionNotice ("A/B is on");
            else if (context.listen) showActionRefusal (hypha::comparison_ui::endThenRetry);
            else if (const auto* reason = liveCompareEntryRefusal (false); *reason != 0)
                showActionRefusal (reason);
            else showCandidateCompareMenu();
            break;
        }
        case Command::candidateA:          requestListenSelect (true); break;
        case Command::candidateB:          requestListenSelect (false); break;
        case Command::endCandidateCompare: requestListenEnd(); break;
        default: break;
    }
}
#endif
