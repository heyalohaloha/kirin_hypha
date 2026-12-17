// Class-scope declarations included by PluginProcessor.h; not a standalone header.
// POST の出力を取る活動を、今の状態で始めてよいか（OutputOwnership.h の表）。どの入口もこれで決める。
hypha::output_owner::States outputStates() const;
hypha::output_owner::Decision outputDecision (hypha::output_owner::Activity) const;
// Reference の外の状態（形式・書き出し・bypass・live 比較・PRE/POST Blind・Keep／Record）。Reference の controller が
// 自分の入口で聞く。
hypha::output_owner::States externalOutputStates() const;
// Reference の中の出力の状態（選んだ役・Blind・下げた A）。待たせた LISTEN が自分の RETURN と新しい試聴を分ける。
hypha::output_owner::States referenceOwnOutputStates() const;
#if defined (KIRIN_HYPHA_APP_REF_TRIAL) && ! KIRIN_HYPHA_PRE_DISPLAY
    // No UI, persistence or global destination. Bind only a private test transport.
    hypha::app_compare::RefOutput* appRefTrialEndpoint() noexcept
    { return role == Role::Post ? &appRefOutput : nullptr; }
   #if defined (KIRIN_HYPHA_TEST_WALL_CLOCK)
    bool prepareAppTrialOwnershipFixture();
    void appTrialHoldA();
    void appTrialScheduleReturnInterleave();
    bool withAppTrialOwnershipLocks (const std::function<void()>&);
   #endif
#endif
