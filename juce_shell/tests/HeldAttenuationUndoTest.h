#pragma once
// Undoing an approval that lowered A, at the moment the first block of the song may already be on its way: the audio
// thread starts to raise A only in a block without a role's output, and not at all once the song has been heard.
// Included by reference_lower_a_test.cpp inside its anonymous namespace (closeTo, ref).
void verifyUndoWaitsForTheRoles()
{
    const auto undone = [] (bool heardFirst, double before, bool returnPressed)
    {
        ref::HeldAttenuation held;
        std::atomic<std::uint64_t> heard { 4 };
        juce::AudioBuffer<float> block (2, 512);
        const auto run = [&] (bool rolesSilent)
        {
            for (int c = 0; c < 2; ++c) juce::FloatVectorOperations::fill (block.getWritePointer (c), 1.0f, 512);
            held.apply (block, true, rolesSilent);
            return block.getSample (0, 511);
        };
        const auto level = [] (double db) { return static_cast<float> (std::pow (10.0, db / 20.0)); };
        held.prepare (48'000.0);
        if (before < 0.0) held.hold (before);
        held.hold (-8.0);
        for (int index = 0; index < 10; ++index) run (true);
        require (held.settled() && closeTo (run (true), level (-8.0)), "A is 8 dB down before the song starts");
        // The refusal is answered while the first block of the song is being made.
        held.restore (before, &heard, 4);
        require (closeTo (held.targetDb(), before) && ! held.settled(), "the undo is told at once, and nothing starts before it is done");
        require (closeTo (run (false), level (-8.0)), "the block that carries the song keeps the level the song was matched to");
        if (heardFirst) heard.fetch_add (1);
        if (returnPressed) { held.requestReturn(); held.restore (before, &heard, 4); }
        const auto first = run (true);
        float loudest = first;
        for (int index = 1; index < 80; ++index)
        {
            const auto now = run (true);
            require (now >= loudest - 1.0e-6f && now - loudest < 512.0f / 24'000.0f + 1.0e-4f, "it rises evenly, without a step");
            loudest = now;
        }
        const double expected = returnPressed ? 0.0 : heardFirst ? -8.0 : before;
        require (heardFirst && ! returnPressed ? closeTo (first, level (-8.0)) : first > level (-8.0) && first < level (-8.0) + 0.03f,
                 "A comes up over half a second, or stays when the song was heard");
        require (closeTo (held.targetDb(), expected) && closeTo (run (true), level (expected)) && held.settled(), "and ends where it belongs");
        require (held.held() == (expected < 0.0) && ! held.returning(), "RETURN is offered exactly while A is down");
        require (held.takeKept() == (heardFirst && ! returnPressed) && ! held.takeKept(), "a kept approval is told once");
    };
    for (const bool heardFirst : { false, true })
        for (const double before : { 0.0, -3.0 })
            for (const bool returnPressed : { false, true })
                undone (heardFirst, before, returnPressed);
}
