#pragma once
// Native registry integration: mismatched registration remains rejected,
// only a subsequent exact selected PRE lookup gets a distinct reason.
inline void verifyStoppedBuildMismatchNotice (hypha::signal_product::EndpointIdentity base)
{
    using namespace hypha::signal_product;
    hypha::tests::ProductTestClock clock;
    auto p = describedStopped (base, "Logic Pro", "AUHostVersion 0x000c0400", 1);
    auto z = p;
    put (p.project, "961c2a4e-aaaa-4c8e-9d2b-0a1b2c3d4e5f");
    put (z.project, "961c2a4e-aaaa-4c8e-9d2b-0a1b2c3d4e5f");
    put (p.instance, "noticepre"); p.post=0;
    put (z.instance, "noticepost"); z.post=1;
    const auto* api=kirin_hypha_product_signal_v1();
    const auto zToken=api->registerEndpoint(&z); require(zToken!=0,"notice POST registered");
    hypha::fault::Notices notices;
    using Id = hypha::fault::Id;
    auto old=p; old.build[0]=old.build[0]=='0'?'1':'0';
    require(!api->registerEndpoint(&old),"different build PRE rejected");
    RunSpec request{}; request.plan=request.revision=request.pair=request.automatic=1;
    put(request.project,"961c2a4e-aaaa-4c8e-9d2b-0a1b2c3d4e5f");put(request.preId,"noticepre");
    {
        admission_diag::Scope observed;
        require(!api->preparePair(zToken,&request),"mismatch has no preparation");
        require(observed.first && std::strcmp(observed.first,"PAIR_BUILD_MISMATCH")==0,"exact mismatched PRE diagnostic");
        notices.observeMeasurement (hypha::fault::measurement (stoppedRegistryFeedback (observed.first), 0), 1., false);
        const auto issue = notices.current (1.);
        require (issue == Id::build, "rejected build is visible");
        const auto words = hypha::fault::copy (issue);
        require (words.first.isNotEmpty() && words.next.isNotEmpty()
            && words.code.contains (hypha::fault::find (Id::build)->code), "build, remedy and diagnostic code");
    }
    const auto pToken=api->registerEndpoint(&p);require(pToken!=0,"same build PRE registered");
    {
        admission_diag::Scope observed;
        api->preparePair(zToken,&request);
        require(!observed.first || std::strcmp(observed.first,"PAIR_BUILD_MISMATCH")!=0,"same BUILD clears mismatch on next read");
        notices.observeMeasurement (hypha::fault::measurement (observed.first ? stoppedRegistryFeedback (observed.first) : "", 0),
                                    2., pToken != 0);
        require (notices.current (2.) == Id::none, "successful registration retires the build notice");
    }
    api->detach(pToken);api->detach(zToken);api->collectRetired();
}
