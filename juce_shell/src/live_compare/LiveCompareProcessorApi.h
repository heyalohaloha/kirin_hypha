// Class-scope declarations included by PluginProcessor.h; not a standalone header.
// Live PRE/POST compare (stage 1): explicit POST session control and status for the editor.
// A press that waited passes the restore and pair ticket of its press; a new press takes the latest one.
// lastSide: the LISTEN press starts on the side LISTEN last chose (INV-LC4); BLIND and A/B start on POST.
hypha::live_compare::StartResult startLiveCompare (std::optional<std::uint64_t> pressedTicket = std::nullopt,
                                                   bool lastSide = false, bool captureListenSpan = true);
// LISTEN（reuseSession なら LIVE BLIND）を始めてよいか。出力の持ち主の表（outputDecision）の答え。
hypha::live_compare::StartResult liveCompareAdmission (bool reuseSession) const noexcept;
// INV-LC16：窓を閉じた間の AUTO（message thread だけ）。開き直した窓が同じ session なら続ける。
hypha::live_compare::ProcessorState::AutoRest& liveCompareAutoRest() noexcept { return liveCompare.autoRest; }
// No DAW tells a plug-in that a realtime bounce runs: true once per plug-in, at the first started LISTEN, BLIND or A/B.
bool takeRealtimeBounceNotice() noexcept { return ! std::exchange (liveCompare.realtimeBounceNoticeGiven, true); }
// LISTEN の開始と終わりだけで進む番号。ループの折り返しや再生の途切れでは変わらない（sessionGeneration と別）。
std::uint64_t liveCompareListenSession() const noexcept { return liveCompare.listenSession.load (std::memory_order_acquire); }
void stopLiveCompare (hypha::live_compare::RecoveryReason reason = hypha::live_compare::RecoveryReason::none);
void invalidateLiveComparePair() noexcept;
// A restore or a pair change moves this ticket. A press that waits (LISTEN after RETURN) keeps the
// ticket of its press and never starts across a change of it, even back to the same PRE id and name.
std::uint64_t restoreOrPairTicket() const noexcept { return liveCompare.authority.ticket(); }
void selectLiveComparePre (bool pre) noexcept;
void setLiveCompareGain (float linear) noexcept;
hypha::live_compare::MatchResult measureLiveCompare(bool selectedSpan = false);
void serviceLiveMatchSpan();
hypha::live_compare::MatchResult measureWholeLiveMatch(const hypha::live_compare::Ring& ring, std::uint32_t rate);
bool wholeMatchPreferred() const noexcept { return liveCompare.wholeMatchPreferred.load(std::memory_order_acquire); }
void setWholeMatchPreferred(bool enabled) noexcept;
void requestLiveCompareMatch (bool confirmEveryPlan = false);
void serviceLiveCompareMatch();
bool takeLiveCompareMatch (hypha::live_compare::MatchPlan&, bool& applied);
hypha::live_compare::MatchApplication applyLiveCompareMatch (const hypha::live_compare::MatchPlan&, hypha::live_compare::MatchChoice);
bool followLiveCompareGain (double preDb); // INV-LC16: AUTO moves PRE only
// MATCH on/off in a LISTEN (INV-LC13): off keeps the match for on; not turned when there is nothing to turn.
// On caps a kept boost at the approved ceiling for PRE's true peak now; without AUTO (following) that reads TP LIMIT.
hypha::live_compare::MatchToggle setLiveCompareMatchOn (bool on, bool following = false);
void kirinHostDelayCompensationStateChanged (bool enabled) override; // INV-LC8, AAX only
void kirinHostInstanceGroup (juce::uint64 group, bool valid) override; // INV-LC9, AAX only
void returnLiveComparePostToNormal() noexcept;
bool takeLiveCompareGuardTrip() noexcept;
hypha::live_compare::OffsetEstimate measureLiveCompareOffset();
hypha::live_compare::WideOffset searchLiveCompareWideOffset (bool recentFirst = false);
void serviceLiveContentTiming();
bool alignLiveCompare (const hypha::live_compare::OffsetMonitor::Step&, const hypha::live_compare::OffsetEstimate&) noexcept;
bool liveCompareAlignPending() const noexcept;
hypha::live_compare::PreAlignInput preAlignInput (hypha::live_compare::PreAlignEvent) const noexcept;
void preAlignEvent (hypha::live_compare::PreAlignEvent) noexcept;
bool candidateAlignUnconfirmed() const noexcept;
bool liveContentPathProven (const hypha::live_compare::Status&) const noexcept;
bool liveCompareAutoAlign() const noexcept; // INV-LC28, on unless the user turned it off
void setLiveCompareAutoAlign (bool enabled) noexcept;
std::int64_t liveCompareAlignFrames() const noexcept; // frames PRE is read later than K alone says
double liveCompareAlignMs() const noexcept;           // the same, at the rate the ring counts in
hypha::live_compare::OffsetMonitor::Step liveContentTimingObservation() const noexcept;
bool noticeLiveCompareContentTiming (const hypha::live_compare::OffsetEstimate&) noexcept;
void kirinHostTimelineReset (bool transportKnown, bool playing) override;
std::uint32_t liveComparePlaybackRun() const noexcept;
#ifdef KIRIN_HYPHA_TEST_WALL_CLOCK
hypha::live_compare::LivePinResult pinLiveCompareForBlind (hypha::meter_context::MeterContext);
#endif
hypha::live_compare::Status liveCompareStatus() const noexcept;
bool analysisPairingLoopBlocked() const noexcept;
hypha::live_compare::LoopPairingBlock analysisPairingLoopBlock() const noexcept;
bool liveCompareSupported() const noexcept;
hypha::live_compare::ChainTimingView chainTimingView() const noexcept; // POST, display only
bool aaxMultiMonoMember() const noexcept;
const char* aaxPostMonoComparisonReason() const noexcept; // display only
bool takeLiveComparePreWait() noexcept;
bool serviceLiveCompare();
void finishLiveCompare();
bool liveCompareNeedsService() const noexcept;
hypha::live_compare::StartResult beginLiveBlind (std::optional<std::uint64_t> pressedTicket = std::nullopt);
void serviceLiveBlind();
bool approveLiveBlindMatch (std::uint64_t generation);
hypha::live_compare::LiveBlindStatus liveBlindStatus() const;
bool selectLiveBlind (int stimulus);
bool revealLiveBlind();
// Accepted choice: true=PRE/A, false=POST/B, nullopt=not accepted. Non-RT only.
std::optional<bool> acceptLiveBlindPreference (int source, std::uint64_t generation, std::uint32_t epoch);
bool nextLiveBlindPreferenceRound (std::uint64_t generation, std::uint32_t epoch);
bool revealLiveBlindPreference (std::uint64_t generation, std::uint32_t epoch);
std::optional<hypha::live_compare::GainSnapshot> liveBlindApprovedPreferenceGain (std::uint64_t generation, std::uint32_t epoch) const;
void closeLiveBlind();
// Message thread only: the trial's answers for the window, kept while it is closed and never saved.
std::shared_ptr<hypha::live_blind_ui::TrialMemory> liveBlindTrialMemory();
void forgetBlindTrial(); // END, a restore or a changed pair, also without a window

// Explicit, unsaved A/B selection; the normal PRE pair is never changed.
hypha::live_compare::StartResult startCandidateCompare (const juce::String& pre2, bool placementConfirmed,
    std::optional<std::uint64_t> pressedTicket = std::nullopt);
bool candidateReturning() const noexcept { return liveCompare.candidate.returning.load (std::memory_order_acquire); }
bool candidateCompareActive() const noexcept { return liveCompare.candidate.token.load (std::memory_order_acquire) != 0 && ! candidateReturning(); }
int candidateMatchSecondsRemaining() const noexcept { return liveCompare.renderer.matchSecondsRemaining(); }
bool candidateBypassed() const noexcept;
bool candidateHostInactive() const noexcept;
// VST3 setActive: false while the host has switched this insert off (it is then not called at all).
bool hostComponentIsActive() const noexcept { return liveCompare.candidate.hostActive.load (std::memory_order_acquire); }
bool candidateMeasurementIsolated() const noexcept { return liveCompare.candidate.isolated.load (std::memory_order_acquire); }
// INV-AB6: the return ended at its deadline alone and B may still carry the comparison's audio.
// LISTEN, BLIND and measurement go on; Record accept nothing until the ordinary path is proven.
bool candidateTailPending() const noexcept { return liveCompare.candidate.tail.load (std::memory_order_acquire) != 0; }
bool candidateTrackMismatch() const noexcept { return liveCompare.candidate.trackMismatch; }
void serviceCandidateCompare();
void endCandidateCompare() noexcept;
bool returnBlindToCandidateListen();
bool takeCandidateBlindReturned() noexcept { return liveCompare.candidate.blindReturned.exchange (false, std::memory_order_acq_rel); }
void stopCandidateReceiver();
juce::String liveComparePreInstance() const;
void processCandidateReceiver (hypha::live_compare::Ring&, const hypha::live_compare::BlockClock&,
                               juce::AudioBuffer<float>&, bool usable, bool offline) noexcept;

// The scope belongs to this ended LIVE trial, not an unrelated capture or comparison.
std::uint64_t liveCompareReturningScope() const noexcept
{ return candidateReturning() ? liveCompare.candidate.scope
    : !liveCompare.sessionActive.load() ? liveCompare.blindScope.load (std::memory_order_acquire) : 0; }
