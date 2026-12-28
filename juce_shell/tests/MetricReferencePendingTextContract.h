#pragma once
#include <memory>

namespace metric_pending_text_contract
{
inline void verify (const std::shared_ptr<const metric_face::MetricChassisPair>& bank, int width, int height)
{
    using observatory::Role;
    const std::unique_ptr<observatory::View> viewHeap (new observatory::View(Role::post, bank));
    auto& view = *viewHeap;
    metric_text_contract::prepare (view, Role::post, width, Face::psr);
    view.setSize (width, height);
    auto frame = metric_text_contract::frameFor ({Role::post, Face::psr, Status::ready, "Ready Reference", "Cue A"});
    frame.own = frame.pre = metric_needle::missing;
    frame.reference = 14.34;
    frame.band = {10.34, 15.34};
    const auto helpPoint = view.getLocalBounds().getCentre();
    const auto zero = juce::String ("0 = 12.34 dB");
    const auto title = juce::String ("Cue A");
    const auto shortWait = i18n::tr ("PREPARING");
    const auto fullWait = i18n::tr ("Preparing comparison (about 3 s)");
    const auto font = metric_text_contract::wordFont (width, height, typography::TextRole::legend);
    text_style::ShownTextLog shown;
    const auto initial = [&] { shown.clear(); return render (view); };
    const auto at = [&] (const juce::String& token, bool whole = false)
    {
        for (int i = 0; i < shown.texts().size(); ++i)
            if (whole ? shown.texts()[i] == token : shown.texts()[i].contains (token)) return i;
        return -1;
    };
    const auto bounds = [&] (int index) { return shown.areas()[static_cast<std::size_t> (index)]; };
    const auto namesAndZero = [&]
    {
        const auto z = at (zero), song = at (title);
        check (z >= 0 && song >= 0, "reference ZERO and song stay painted while only live PSR awaits its window");
        const auto a = bounds (z), b = bounds (song);
        check (z == song || ! a.intersects (b), "reference zero and its song never overlap");
        return std::array<juce::Rectangle<float>, 2> {a, b};
    };

    check (view.setMetricFrame (frame), "new measured Reference paints");
    const auto steady = initial();
    const auto anchors = namesAndZero();
    const auto tick = at ("0", true);
    check (tick >= 0, "real zero scale is drawn");
    const auto zeroTick = bounds (tick).getSmallestIntegerContainer();
    check (view.metricHelpAt (helpPoint) != fullWait, "ready without a wait does not announce one");
    frame.liveWindowPending = true;
    check (view.setMetricFrame (frame), "pending-only status invalidates the metric paint");
    const auto waiting = initial();
    check (namesAndZero() == anchors, "live pending does not move reference text");
    check (differences (steady, waiting, zeroTick) == 0, "live pending leaves zero scale ink and color untouched");
    check (differences (steady, waiting, anchors[0].getSmallestIntegerContainer()) == 0
        && differences (steady, waiting, anchors[1].getSmallestIntegerContainer()) == 0,
        "reference zero and name keep their rendered pixels and colors");
    check (font.getHeight() >= 12.0f, "readout never uses less than twelve pixels");
    int waitCount = 0;
    for (int i = 0; i < shown.texts().size(); ++i)
    {
        const auto word = shown.texts()[i];
        if (! word.contains (shortWait)) continue;
        check (word.startsWith ("PRE ") || word.startsWith ("POST "), "wait belongs only to a live value, not the reference name");
        const auto where = bounds (i);
        check (view.getLocalBounds().toFloat().contains (where) && ! where.intersects (anchors[0]) && ! where.intersects (anchors[1]),
            "live waiting word fits its own cell and does not overlap zero or song");
        check (text_style::shownWidth (font, word, text_style::LabelPolicy::fixed) <= where.getWidth() + 0.5f,
            "even at 125 percent the live badge keeps its font and is never clipped");
        ++waitCount;
    }
    if (width == 900) check (waitCount > 0, "a large live value cell carries a visible wait");
    check (view.metricHelpAt (helpPoint) == fullWait && view.metricHelpAt ({-1, -1}).isEmpty(),
        "the existing full wait explanation is reachable in the relevant face only, even without an inline badge");
    check (! view.setMetricFrame (frame), "equal repeated pending does not repaint");
    frame.liveWindowPending = false;
    check (view.setMetricFrame (frame), "ending only the waiting state repaints");
    check (differences (steady, initial(), steady.getBounds()) == 0, "ready-pending-ready restores exact pixels");
    frame.status = Status::measuring;
    check (view.setMetricFrame (frame), "unmeasured Reference is a distinct state");
    initial();
    check (at (zero) < 0 && at (shortWait) >= 0 && view.metricHelpAt (helpPoint) != fullWait,
        "an unmeasured Reference retains its own no-zero status, not the live pending help");
}

// Keep the accepted ivory geometry and check what the real View painted,
// not just the candidate text returned by a layout helper.
inline void verifyIvory (const std::shared_ptr<const metric_face::MetricChassisPair>& bank,
                         observatory::Role role, int width, int height)
{
    const std::unique_ptr<observatory::View> viewHeap (new observatory::View(role, bank));
    auto& view = *viewHeap;
    metric_text_contract::prepare (view, role, width, Face::psr);
    view.setSize (width, height);
    view.setMeterMaterial (meter_material::Material::ivory);
    auto frame = metric_text_contract::frameFor ({role, Face::psr, Status::ready, "Ready Reference", "Cue A"});
    frame.own = frame.pre = metric_needle::missing;
    frame.reference = 14.34;
    frame.band = {10.34, 15.34};
    const auto zero = juce::String ("0 = 12.34 dB"), title = juce::String ("Cue A");
    const auto fullWait = i18n::tr ("Preparing comparison (about 3 s)");
    const auto shortWait = i18n::tr ("PREPARING");
    const auto helpPoint = view.getLocalBounds().getCentre();
    text_style::ShownTextLog shown;
    const auto paint = [&] { shown.clear(); return render (view); };
    const auto areaFor = [&] (const juce::String& value, bool exact = false)
    {
        for (int i = 0; i < shown.texts().size(); ++i)
        {
            const auto text = shown.texts()[i];
            if (exact ? text == value : text.contains (value))
                return shown.areas()[static_cast<std::size_t> (i)].getSmallestIntegerContainer();
        }
        return juce::Rectangle<int>();
    };
    const auto anchors = [&] { return std::array<juce::Rectangle<int>, 3> {areaFor (zero), areaFor (title), areaFor ("0", true)}; };
    check (view.setMetricFrame (frame), "ivory has a measured reference");
    const auto steady = paint();
    const auto ready = anchors();
    for (const auto& box : ready)
        check (! box.isEmpty() && steady.getBounds().contains (box), "ivory paints a zero, the song and the scale zero");
    check (ready[0] == ready[1] || ! ready[0].intersects (ready[1]), "the ivory zero does not overlap a separately painted name");

    frame.liveWindowPending = true;
    check (view.setMetricFrame (frame), "ivory repaints when only live facts start waiting");
    const auto waiting = paint();
    check (anchors() == ready, "ivory does not move reference text or the zero scale while waiting");
    for (const auto& box : ready)
        check (differences (steady, waiting, box) == 0, "ivory reference and scale ink remain exactly the same");
    bool hasWait = false;
    for (const auto& word : shown.texts())
        if (word.contains (shortWait))
        {
            check ((word.startsWith ("PRE ") || word.startsWith ("POST ")) && ! word.contains ("dB"),
                   "only a live value can carry the wait, with no numerical unit");
            hasWait = true;
        }
    if (width == 900) check (hasWait, "the 300% ivory live value cell has room for the wait");
    check (view.metricHelpAt (helpPoint) == fullWait && view.metricHelpAt ({-1, -1}).isEmpty(),
           "the existing full hover appears before a name or other metric help, even if the value is too narrow");
    frame.liveWindowPending = false;
    check (view.setMetricFrame (frame), "ivory repaints when the pending flag clears");
    check (differences (steady, paint(), steady.getBounds()) == 0, "ivory ready-pending-ready recovers the same pixels");
}

inline void run (const std::shared_ptr<const metric_face::MetricChassisPair>& bank)
{
    for (const auto language : {i18n::Language::english, i18n::Language::japanese})
    {
        const i18n::ScopedLanguage scoped (language);
        for (const auto& size : observatory::sizePresets)
        {
            context = "candidate measured reference + live wait " + juce::String (size.width);
            verify (bank, size.width, size.height);
            context = "fallback measured reference + live wait " + juce::String (size.width);
            verify (nullptr, size.width, size.height);
            for (const auto role : {observatory::Role::pre, observatory::Role::post})
            {
                context = juce::String (role == observatory::Role::pre ? "ivory PRE" : "ivory POST")
                    + " measured reference + live wait " + juce::String (size.width);
                verifyIvory (bank, role, size.width, size.height);
            }
        }
    }
}
}
