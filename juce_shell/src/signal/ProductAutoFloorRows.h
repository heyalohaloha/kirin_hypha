// Included once inside the AUTO inventory builder; presentation only.
    // Display copy only. Attach the upper limit to the measurement
    // that used it, not to subsequent rows or a separate floor result.
    const auto usedBound = [&] (const ObservedPoint& p) {
        return std::any_of (upperBounds.begin(), upperBounds.end(), [&] (const FloorUse& stamp) {
            return stamp.origin == p.selection.origin && stamp.trial && stamp.trial == p.trial;
        });
    };
    for (auto& row : view.rows)
    {
        const auto* point = view.lookup (row.origin);
        if (! point) continue;
        bool limited = usedBound (*point);
        if (matrix_read::axis (point->selection.recipeCode))
            for (const auto& other : view.points)
                if (usedBound (other) && (matrix_read::adjacent (other, *point) || matrix_read::adjacent (*point, other)))
                    limited = true;
        if (! limited) continue;
        if (row.state.isNotEmpty()) row.state << " ";
        row.state << juce::String::fromUTF8 (u8"< −144 dBFS");
    }
