#pragma once

#include "HyphaReferenceGuideIntent.h"
#include "HyphaReferenceAppEndHeader.h"

namespace hypha::reference_ui
{
enum class AppPickerGuideLine { ordinary, chooseApp, waitForDaw };

// Editor-local presentation only. "Accepted" refers to the existing UI request
// result, not to an app selection, an audio route or a DAW output observation.
class AppPickerAfterEndGuide final
{
public:
    void accepted (app_compare::PostAppAction action) noexcept
    {
        using Action = app_compare::PostAppAction;
        if (action == Action::stop)
        {
            clearLineage();
            endGeneration = lastGeneration;
        }
        else if (action == Action::choose && mayRestoreGuide)
        {
            pickerBase = lastGeneration;
            pickerGeneration = 0;
            mayRestoreGuide = false;
        }
        else if (action == Action::start || action == Action::change)
            clearLineage();
    }

    AppPickerGuideLine observe (const app_compare::PostAppSnapshot& view, bool checkGuideVisible) noexcept
    {
        using Phase = app_compare::PostAppSnapshot::Phase;
        using Reason = app_compare::PostHelperLifecycle::Reason;
        using Line = AppPickerGuideLine;
        if (! checkGuideVisible || ! view.twoMix || ! view.hostLive || view.phase == Phase::hidden)
        {
            *this = {};
            return Line::ordinary;
        }
        if (view.generation < lastGeneration)
            clearLineage();
        lastGeneration = view.generation;
        if (! pickerBase)
        {
            if (view.generation != endGeneration)
                clearLineage();
            else
                mayRestoreGuide = endGeneration && appEndReturnedToDaw (view);
            return Line::ordinary;
        }
        if (view.generation <= pickerBase)
            return Line::ordinary; // old frame while the accepted picker request is pending
        if (! pickerGeneration)
            pickerGeneration = view.generation;
        if (view.generation != pickerGeneration || view.selectedPid > 1 || view.selectedName.front() != '\0'
            || view.hearingApp || view.phase == Phase::ready || view.phase == Phase::matching
            || view.phase == Phase::listening || view.phase == Phase::unavailable
            || view.replacementFailure != Reason::none
            || (view.reason != Reason::none && view.reason != Reason::stopped))
        {
            clearLineage(); // a real selection, terminal reason or different picker takes precedence
            return Line::ordinary;
        }
        if (view.reason != Reason::stopped || (view.phase != Phase::idle && view.phase != Phase::recovering))
            return Line::ordinary;
        if (app_compare::showsAppReturnPending (view))
            return Line::waitForDaw;
        if (view.phase != Phase::idle)
            return Line::ordinary;
        mayRestoreGuide = true; // permit another no-choice opening from this same guide
        return appEndReturnedToDaw (view) ? Line::ordinary : Line::chooseApp;
    }

private:
    void clearLineage() noexcept
    {
        endGeneration = pickerBase = pickerGeneration = 0;
        mayRestoreGuide = false;
    }
    std::uint64_t lastGeneration = 0, endGeneration = 0, pickerBase = 0, pickerGeneration = 0;
    bool mayRestoreGuide = false;
};
}
