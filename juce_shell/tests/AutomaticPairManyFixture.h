#pragma once
#include <vector>

// Real product processors in ReferenceValidationStorageSandbox only.
// No DAW, no existing user state. One sorted candidate at a time (33..40).
class ManyPairTest : private juce::Timer
{
public:
    explicit ManyPairTest (int ordinal) : target (ordinal - 1)
    {
        for (int i=0; i<40; ++i)
        {
            pres.push_back (make (Processor::Role::Pre));
            posts.push_back (make (Processor::Role::Post));
        }
        startTimer (50);
    }
    ~ManyPairTest() override
    {
        stopTimer();
        for (auto& p : posts) p->releaseResources();
        for (auto& p : pres) p->releaseResources();
    }
    bool passed = false;
private:
    static std::unique_ptr<Processor> make (Processor::Role role)
    {
        juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_VST3);
        auto p = std::make_unique<Processor> (role);
        hypha::tests::prepareFixtureProcessor (*p, 48000, 512);
        return p;
    }
    void finish (bool ok, const char* reason)
    {
        passed = ok; std::cout << (ok ? "PASS" : "FAIL") << ": H752-A auto sorted PRE "
            << target+1 << " of 40: " << reason << std::endl;
        stopTimer(); juce::MessageManager::getInstance()->stopDispatchLoop();
    }
    void timerCallback() override
    {
        const auto now = Clock::now();
        if (now - started >= std::chrono::seconds (110)) return finish (false,"fixture setup timeout");
        for (const auto& p:pres) if (! hypha::tests::fixtureStorageReady (*p)) return;
        for (const auto& p:posts) if (! hypha::tests::fixtureStorageReady (*p)) return;
        if (candidates.isEmpty())
        {
            bool complete = false;
            auto list = posts[target]->enumeratePreCandidates (&complete);
            if (! complete || list.size()!=40) return;
            candidates = std::move (list);
        }
        // Claim the other 39 exact PREs explicitly; only the tested ordinal remains free.
        while (next < 40 && next == target) ++next;
        if (next < 40)
        {
            auto& p = *posts[next];
            const auto& c = candidates[next];
            if (p.pairedPreInstanceId() != c.instanceId
                && ! p.setPairCandidate (c.instanceId, c.hasName ? c.name : juce::String())) return;
            if (p.pairedPreInstanceId() != c.instanceId) return;
            ++next;
            return;
        }
        auto& p = *posts[target];
        if (! admitted)
        {
            bool complete = false;
            const auto claims = p.enumeratePostPairClaims (&complete);
            if (! complete || claims.size()!=39) return;
            for (int i=0; i<40; ++i)
            {
                if (i==target) continue;
                bool seen = false;
                for (const auto& claim:claims)
                    if (claim.hasPairedPreInstanceId && claim.pairedPreInstanceId==candidates[i].instanceId
                        && claim.instanceId==posts[i]->instanceId()) seen = true;
                if (! seen) return;
            }
            if (! p.automaticPairNeedsService()) return finish (false,"fresh target not eligible");
            admitted = true; eligibleAt = now; preview = p.createPairPreview();
        }
        if (p.pairedPreInstanceId().isNotEmpty())
        {
            if (p.pairedPreInstanceId()!=candidates[target].instanceId) return finish(false,"wrong PRE");
            if (p.isRecording() || p.liveCompareStatus().active) return finish(false,"unexpected output owner");
            return finish(true,"sole available PRE paired with normal automatic transaction");
        }
        if (now - eligibleAt >= std::chrono::seconds(5)) return finish(false,"no auto pair in five seconds");
        if (! preview) return;
        if (now - requestedAt > std::chrono::milliseconds(1100)
            && hypha::pair_preview::request(preview)) requestedAt = now;
        KirinPairPreviewValue value {};
        if (! kirin_hypha_pair_preview_poll(preview.get(),&value) || ! value.complete || ! value.has_single) return;
        if (juce::String::fromUTF8(value.candidate.instance_id)!=candidates[target].instanceId)
            return finish(false,"preview resolved a different candidate");
        (void) p.tryAutomaticPair (preview.get(),value);
    }
    int target, next = 0;
    bool admitted = false;
    std::vector<std::unique_ptr<Processor>> pres, posts;
    juce::Array<Processor::PreCandidate> candidates;
    hypha::pair_preview::Ticket preview;
    Clock::time_point started = Clock::now(), eligibleAt, requestedAt;
};
