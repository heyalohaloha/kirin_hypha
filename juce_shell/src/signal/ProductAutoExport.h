// Included in ProductController's anonymous namespace, POST only.
// Seal the original committed series, not a later edited replay or a label.
void freezeAutoFile (KirinMeasureDisplayOwner* owner, hypha::measure_face::AutoSnapshot& view, bool stopped)
{
    using namespace hypha::measure_face;
    using namespace hypha::signal_product;
    if (view.fileToken || ! view.measured || ! view.run
        || ! kirin_hypha_auto_curves_begin (owner, view.run, stopped)) return;
    std::set<double> levels, frequencies;
    for (const auto& p : view.points)
    {
        const auto& plan = p.selection;
        if (! p.selectable() || plan.origin.run != view.run) continue;
        const auto& focus = plan.segments[plan.focus];
        if (plan.recipeCode == 11 && levels.count (focus.peakDbfs)) continue;
        if (plan.recipeCode == 12 && frequencies.count (focus.hz)) continue;
        SignalSnapshot detail;
        detail.selection = plan;
        exposeStaticSeries (view, detail);
        for (const auto& s : detail.results)
        {
            if (! s.matches (plan) || s.trial != p.trial || s.revision != view.revision) return;
            // The added frequencies go as a curve of their own, so the others keep
            // their rows.
            std::vector<FileBin> bins, extra;
            bins.reserve (s.bins.size());
            for (const auto& b : s.bins)
            {
                FileBin dest;
                dest.x = b.x;
                dest.reason = b.missingReason.toRawUTF8();
                dest.mask = b.coherent ? 32u : 0u;
                const std::optional<double> source[] { b.pre, b.post, b.delta, b.low, b.high };
                for (unsigned i = 0; i < 5; ++i)
                    if (source[i]) { dest.value[i] = *source[i]; dest.mask |= (1u << i); }
                const std::array<double,5> vals{dest.value[0],dest.value[1],dest.value[2],dest.value[3],dest.value[4]};
                dest.mask=export_proof::mask(dest.mask,vals,dest.x,dest.reason);
                if (! dest.mask && b.missingReason.isEmpty()) dest.reason="NO QUALIFIED RESPONSE";
                (b.added ? extra : bins).push_back (dest);
            }
            std::uint32_t axis = 0; // Hz
            switch (s.metric)
            {
                case Metric::envelopeDb: case Metric::impulse:
                case Metric::loudness: case Metric::decay: axis = 1; break; // ms
                case Metric::staticDb: axis = 2; break; // dBFS
                case Metric::load: axis = 4; break; // buffer frames
                case Metric::loopback: axis = 5; break; // take index
                case Metric::phaseRad: case Metric::delayMs: case Metric::imdDbc: case Metric::aliasDbc:
                case Metric::stereo: case Metric::responseDb: case Metric::harmonicDbc: break;
            }
            const auto aligned = s.metric != Metric::load && s.metric != Metric::loopback
                && ! (s.metric == Metric::phaseRad && s.reference == "RAW");
            FileSeries curve { view.run, s.plan, s.trial, static_cast<std::uint32_t> (s.origin.ordinal),
                               axis, s.reference.toRawUTF8(), s.band.toRawUTF8(), s.unit.toRawUTF8(),
                               bins.data(), bins.size(), s.row.value_or (0.), s.row ? 1u : 0u, aligned ? 1u : 0u, 0u };
            if (! kirin_hypha_auto_curve (owner, &curve)) return;
            if (extra.empty()) continue;
            curve.bins = extra.data(); curve.count = extra.size(); curve.added = 1u;
            if (! kirin_hypha_auto_curve (owner, &curve)) return;
        }
        // A selectable measurement that yields no writable series is not
        // evidence for this level/frequency, and may not suppress a later one.
        if (! detail.results.empty())
        {
            if (plan.recipeCode == 11) levels.insert (focus.peakDbfs);
            if (plan.recipeCode == 12) frequencies.insert (focus.hz);
        }
    }
    view.fileToken = kirin_hypha_auto_seal (owner, view.run, stopped);
}
