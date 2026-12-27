use super::{function_body, PROCESSOR_CPP};

// INV-LC9: Pro Tools processes the channels of a multi-mono set on parallel threads, so AAX offers
// the live compare only on stereo instances and on the only instance of a group (a mono track).
// JUCE patch 0010 names the group before the first prepare; a PRE that is one channel of a set
// stamps its ring, and POST refuses it with the reason.
#[test]
fn live_compare_never_runs_on_one_channel_of_a_multi_mono_set() {
    let patch = source_fixture!(include_str!(
        "../../juce_shell/patches/0010-aax-instance-group.patch"
    ));
    assert!(patch.contains("Controller()->GetInstanceGroupID (&kirinGroup) == AAX_SUCCESS"));
    assert!(patch.contains("kirinGroup != kAAX_InstanceGroupID_Undefined"));
    assert!(patch.contains("pluginInstance->kirinHostInstanceGroup (static_cast<uint64> (kirinGroup), kirinGroupKnown);"));
    // Line 870 of the wrapper after patch 0009 is EffectInit's `processingSidechainChange = false;`,
    // just before `auto err = preparePlugin();`: the group is named before the first prepare.
    assert!(patch.contains("@@ -870,0 +871,4 @@"));
    let apply = source_fixture!(include_str!("../../scripts/apply_juce_patches.sh"));
    let verify = source_fixture!(include_str!("../../scripts/verify_juce_patch_state.sh"));
    assert!(apply.contains("0010-aax-instance-group.patch"));
    assert!(verify.contains("0010-aax-instance-group.patch::--unidiff-zero --ignore-whitespace"));
    let hook = function_body(
        PROCESSOR_CPP,
        "void KirinHyphaProcessorBase::kirinHostInstanceGroup",
    );
    assert!(hook.contains("liveCompare.aaxGroup.assign"));
    let member = function_body(
        PROCESSOR_CPP,
        "bool KirinHyphaProcessorBase::aaxMultiMonoMember",
    );
    assert!(member.contains("wrapperType == wrapperType_AAX && getTotalNumInputChannels() < 2 && ! liveCompare.aaxGroup.alone()"));
    let prepare = function_body(
        PROCESSOR_CPP,
        "void KirinHyphaProcessorBase::prepareLiveCompareForPreparedFormat",
    );
    assert!(prepare.contains("publishPreRingForPreparedFormat (true)"));
    let publish = function_body(
        PROCESSOR_CPP,
        "void KirinHyphaProcessorBase::publishPreRingForPreparedFormat",
    );
    assert!(
        publish.contains("aaxMultiMonoMember() ? hypha::live_compare::ringSourceMultiMono : 0u")
    );
    let start = function_body(
        PROCESSOR_CPP,
        "hypha::live_compare::StartResult KirinHyphaProcessorBase::startLiveCompare",
    );
    let refused = start
        .find("return StartResult::preMultiMono;")
        .expect("POST refuses a multi-mono PRE");
    let demand = start
        .find("mapping->requestPcm()")
        .expect("POST raises demand");
    assert!(refused < demand, "a refused PRE never sees demand");
    let group = source_fixture!(include_str!(
        "../../juce_shell/src/live_compare/LiveCompareAaxGroup.cpp"
    ));
    assert!(group.contains("it->second == 1"));
}
