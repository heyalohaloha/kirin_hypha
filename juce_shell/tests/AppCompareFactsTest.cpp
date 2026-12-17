#include "../src/app_compare/PostHelperProductFacts.h"
#include "../src/app_compare/PostAppWinDirectPolicy.h"
#include "../src/app_compare/PostHelperNativeReady.h"
#include "../src/app_compare/PostHelperRefCommands.h"

using hypha::app_compare::nativeFormat;

static_assert(nativeFormat(44100.0).rateHz == 44100);
static_assert(nativeFormat(48000.0).rateHz == 48000);
static_assert(nativeFormat(48000.0).clockDomain == 1);
static_assert(nativeFormat(48000.0).formatGeneration == 480);
static_assert(nativeFormat(96000.0).rateHz == 96000);
static_assert(nativeFormat(88200.0).rateHz == 0);
static_assert(nativeFormat(88200.0).clockDomain == 0);
static_assert(nativeFormat(88200.0).formatGeneration == 0);
static_assert(nativeFormat(47999.9).rateHz == 0);

int main()
{
    using namespace hypha::app_compare;
    {
        using namespace win_direct;
        constexpr Process original { 47, 800 };
        if (! eligible (true, true, true, false, .35f)
            || eligible (false, true, true, false, .35f)
            || eligible (true, false, true, false, .35f)
            || eligible (true, true, true, true, .35f)
            || eligible (true, true, true, false, reduced)) return 7;
        if (decision (original, original, true, true, false, reduced, .35f) != Recovery::restore) return 8;
        if (decision (original, original, true, true, false, .6f, .35f) != Recovery::discard
            || decision (original, original, true, true, true, reduced, .35f) != Recovery::discard) return 9;
        if (decision (original, original, false, true, false, reduced, .35f) != Recovery::retain
            || decision (original, original, true, false, false, reduced, .35f) != Recovery::retain
            || decision (original, { 47, 801 }, true, true, false, reduced, .35f) != Recovery::retain) return 10;
        const auto gain = inverse (reduced, false, 100, 100);
        if (gain != 10000.f || inverse (reduced, false, 100, 99) != 1.f
            || inverse (0.f, false, 100, 101) != 1.f || inverse (reduced, true, 100, 101) != 1.f
            || inverse (.5f, false, 120, 121) != 2.f) return 11;
        if (! observedCompensation (.5f, 120, 130, 120, 2.f)
            || ! observedCompensation (.5f, 120, 130, 130, 2.f)
            || ! observedCompensation (1.f, 120, 130, 121, 1.f)
            || observedCompensation (.5f, 120, 130, 119, 2.f)
            || observedCompensation (.5f, 120, 130, 121, 1.f)
            || observedCompensation (.5f, 120, 130, 131, 2.f)
            || observedCompensation (1.f, 0, 130, 0, 1.f)
            || observedCompensation (0.f, 120, 130, 121, 1.f)) return 14;
        float in[] { reduced * .5f, -reduced * .25f }, out[2] {};
        const auto copy = [&] { return correct (reinterpret_cast<unsigned char*> (out),
                                                 reinterpret_cast<const unsigned char*> (in), 1, gain); };
        if (! copy() || std::abs (out[0] - .5f) > .00001f || std::abs (out[1] + .25f) > .00001f) return 12;
        in[0] = .9f;
        if (copy()) return 13; // a queued buffer predating the adjustment
    }
    const PostHelperHello offer {PostHelperHelloKind::offer, 1, 2, 3};
    NativeReceipt bytes {};
    PostHelperNativeReady ready {};
    for (auto reason : {NativeRefusal::permission, NativeRefusal::startFailure, NativeRefusal::captureUnavailable})
    {
        if (! writeNativeRefusal(bytes, offer, reason) || readNativeRefusal(bytes, offer) != reason
            || readPostHelperNativeReady(bytes.data(), bytes.size(), offer, ready)) return 1;
        for (auto index : {0, 4, 8, 16, 24, 33, 47})
        {
            auto bad = bytes;
            bad[static_cast<std::size_t>(index)] ^= 1;
            if (readNativeRefusal(bad, offer) != NativeRefusal::invalid) return 2;
        }
    }
    if (! writePostHelperNativeReady(bytes.data(), bytes.size(), offer, {48000, 2, 1, 2})
        || readNativeRefusal(bytes, offer) != NativeRefusal::invalid) return 3;
    using C = PostHelperLifecycle;
    using Ending = PostHelperRefCommands::CaptureEnding;
    for (auto end : {Ending::permissionDenied, Ending::protectedAudio, Ending::sourceExited, Ending::stoppedOrUnknown})
    {
        PostHelperRefCommands commands;
        const PostHelperRefCommands::SourceEvidence proof {12, 1, 0, true, true};
        commands.request(PostAppAction::choose, 1, PostHelperBundleAdmission::verified);
        commands.observe(1, C::Event::helloVerified);
        commands.observeChoice(1, proof);
        commands.request(PostAppAction::start, 0, PostHelperBundleAdmission::verified);
        if (commands.observeCaptureEnded(2, proof, end).result == PostAppRequestResult::accepted) return 4;
        if (commands.observeCaptureEnded(1, proof, end).effect.actions != (C::restoreA | C::retire)) return 5;
        commands.observe(1, C::Event::quiescent);
        const auto shown = commands.snapshot(true, true, 0);
        const auto expected = end == Ending::permissionDenied ? C::Reason::permission
            : end == Ending::protectedAudio ? C::Reason::protectedAudio
            : end == Ending::sourceExited ? C::Reason::closed : C::Reason::captureUnavailable;
        if (shown.reason != expected || shown.phase != PostAppSnapshot::Phase::unavailable
            || shown.directVolume != PostAppSnapshot::DirectVolume::none) return 6;
    }
    return 0;
}
