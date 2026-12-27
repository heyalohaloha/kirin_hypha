#pragma once

#include "app_compare/PostHelperRefControl.h"

namespace hypha::reference_ui
{
// The Compare menu's END uses stop (not returnToA, which also serves Change App).
// Completion alone does not prove fresh ordinary DAW output: the view must
// also have cleared the existing same-return and local output witnesses.
constexpr bool appEndReturnedToDaw (const app_compare::PostAppSnapshot& app) noexcept
{
    return app.phase == app_compare::PostAppSnapshot::Phase::idle
        && app.reason == app_compare::PostHelperLifecycle::Reason::stopped
        && app.generation != 0 && app.aOutputConfirmed && app.twoMix && app.hostLive && ! app.hearingApp
        && ! app_compare::showsAppReturnPending (app);
}
}
