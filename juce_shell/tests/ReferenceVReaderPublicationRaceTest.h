// Included inside v_direct_test.
inline thread_local std::function<void()> callbackDuringOddPublication;
inline void vDirectBlindDuringPublication (const juce::File& root)
{
    withVersion (root, true, [] (auto& c, R& r, Device& d, auto&, auto&, int&, auto& feed)
    {
        require (c.startBlind (-22, -6), "start a whole-song BLIND trial");
        feed (true, false);
        require (c.selectBlindStimulus (1), "first stimulus selected");
        for (int i = 0; i < 3; ++i) feed (true, false);
        const auto before = Access::blindFacts (r);
        require (before.stimulusOneAudibleFrames > 0, "first stimulus earned credit");
        d.mount (true);
        Access::claim (r);
        auto& t = Access::ticket (r).value();
        // This is a BLIND block, so a paused-A return is handled by the trial.
        feed (true, false);
        require (t.worker->waitPreparedForTest (t.probe.ticket), "prepare replacement");
        const auto timeout = Access::Clock::now() + std::chrono::seconds (2);
        do { Access::prepare (r); } while (!t.staged && Access::Clock::now() < timeout);
        require (t.staged && t.worker->waitIdleForTest(), "reserve the replacement bank");
        int blocks = 0;
        callbackDuringOddPublication = [&] { feed (true, false); ++blocks; };
        Access::setBeforeBankChange (+[] { if (callbackDuringOddPublication) callbackDuringOddPublication(); });
        struct Reset
        {
            ~Reset() { Access::setBeforeBankChange (nullptr); callbackDuringOddPublication = {}; }
        } reset;
        require (Access::awaitCommit (r) && blocks == 1, "one callback at the point between odd generation and bank change");
        const auto during = Access::blindFacts (r);
        require (Access::blindActive (r) && during.trialId == before.trialId
            && during.assignmentCommitmentSha256 == before.assignmentCommitmentSha256
            && during.stimulusOneAudibleFrames == before.stimulusOneAudibleFrames
            && during.stimulusTwoAudibleFrames == before.stimulusTwoAudibleFrames, "odd block preserved trial without credit");
        require (c.selectBlindStimulus (2), "same trial remains usable");
        for (int i = 0; i < 3; ++i) feed (true, false);
        const auto after = Access::blindFacts (r);
        require (after.trialId == before.trialId && after.assignmentCommitmentSha256 == before.assignmentCommitmentSha256
            && after.stimulusTwoAudibleFrames > before.stimulusTwoAudibleFrames, "same trial heard the second stimulus on D2");
    }, false);
}
