void KirinHyphaEditor::publishWatchWindow (bool showing, hypha::watch::Cause cause)
{
    bool blind = false;
    const auto view = showing ? readWatchView (blind) : hypha::watch::ViewCodes {};
    processorRef.setWatchWindow (watchWindowId, showing, view, cause, blind);
}

hypha::watch::ViewCodes KirinHyphaEditor::readWatchView (bool& blind)
{
    hypha::watch::ViewCodes view {};
    {
       #if ! KIRIN_HYPHA_PRE_DISPLAY
        blind = blindRunning() || (referenceView.isVisible()
            && hypha::reference_ui::isBlindSession (referenceView.state().blindPhase));
        const auto restrictedReference = referenceView.isVisible()
            && referenceView.state().comparisonSlot == 3; // B's BALANCE has no wire view
        if (blind || restrictedReference) return {};
       #endif
        using Domain = hypha::observatory::Domain;
        using Range = hypha::observatory::TimeRange;
        using Target = hypha::observatory::ObservationTarget;
        view[2] = observatoryView.target() == Target::absolute ? 1 : 2;
        if (observatoryView.hybridVuVisible())
            view = { 1, 2, view[2], 0 };
        else
        {
            switch (observatoryView.domain())
            {
                case Domain::level:     view[0] = 1; view[1] = 1; break;
                case Domain::time:      view[0] = 2; break;
                case Domain::frequency: view[0] = 3; view[1] = 8; break;
                case Domain::space:     view[0] = 4; view[1] = 9; break;
                case Domain::reference: view[0] = 5; view[1] = 10; break;
                case Domain::measure:   return {}; // No Watch wire domain for MEASURE.
            }
            if (view[0] == 2)
            {
               #if KIRIN_HYPHA_PRE_DISPLAY
                view[1] = 3; // PRE TIME has the existing history page only.
               #else
                using Page = hypha::analysis_navigation::Page;
                switch (hypha::analysis_navigation::publicPage (analysisPage))
                {
                    case Page::meters:     view[1] = 3; break;
                    case Page::run:        view[1] = 4; break;
                    case Page::attack:     view[1] = 5; break;
                    case Page::perceptual: view[1] = 6; break;
                    case Page::absolute:   view[1] = 7; break;
                    case Page::spectrum:   break; // no agreed TIME/spectrum tuple
                }
               #endif
                switch (observatoryView.selectedTimeRange())
                {
                    case Range::seconds30: view[3] = 1; break;
                    case Range::minutes2:  view[3] = 2; break;
                    case Range::minutes10: view[3] = 3; break;
                    case Range::hours2:    view[3] = 4; break;
                    case Range::hours24:   view[3] = 5; break;
                }
            }
        }
    }
    return view;
}
void KirinHyphaEditor::publishUserWatchView()
{
    if (isVisible() && (getPeer() == nullptr || isShowing()))
        publishWatchWindow (true, hypha::watch::Cause::user);
}
