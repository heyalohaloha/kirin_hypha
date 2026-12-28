#pragma once
// 使っていない REFERENCE の見回りが静かなこと（軽さ）。25 個の POST（役は 75、知らせ 40 枚の Library）を 1 つの process に作り、面を出さずに置く。
// 起きる回数（process の文脈の切り替え。混んだ機械の割り込みも入るので線は広め、直す前は 60 前後）を線の下に、Kirin OS の書き替えは静かな間も 2.5 秒以内に、面を出した時はすぐに映す。
#include "../src/reference_audition/ReferenceComparisonController.h"
#include "../src/reference_audition/ReferenceIdleWatch.h"
#include "KirinLibraryFixture.h"
#include <cstring>
#include <iostream>
#include <memory>
#include <vector>
#if ! JUCE_WINDOWS
 #include <sys/resource.h>
 #include <unistd.h>
#endif

inline long referenceQuietWakes()
{
   #if JUCE_WINDOWS
    return -1;
   #else
    rusage usage {};
    getrusage (RUSAGE_SELF, &usage);
    std::cout << "csw voluntary " << usage.ru_nvcsw << " involuntary " << usage.ru_nivcsw << std::endl;
    return usage.ru_nvcsw + usage.ru_nivcsw;
   #endif
}

// 測る道具（外から数える時）が 10 秒の窓を知るための印。
inline void referenceQuietMark (const char* mark)
{
   #if JUCE_WINDOWS
    std::cout << mark;
   #else
    std::cout.flush();
    if (::write (1, mark, std::strlen (mark)) < 0) std::cout << mark;
   #endif
}

inline bool referenceStaysQuiet (const juce::File& sandbox)
{
    namespace ref = hypha::reference_audition;
    const auto root = kirin_library_fixture::copy (sandbox, "quiet");
    if (root == juce::File()) return false;
    constexpr int instances = 25;
    const auto received = root.getChildFile ("library/received");
    received.createDirectory();
    for (int i = 0; i < 40; ++i)
        hypha::storage::writeText (received.getChildFile ("22345678-1234-4234-8234-" + juce::String (100000000000LL + i) + ".json"), "{}");
    std::vector<std::unique_ptr<ref::ReferenceComparisonController>> all;
    for (int i = 0; i < instances; ++i)
    {
        all.push_back (std::make_unique<ref::ReferenceComparisonController> (root));
        const auto id = "12345678-1234-4234-8234-" + juce::String (100000000000LL + i);
        all.back()->configure ({ id, {}, 42, true, "1.1.60" }, 48000, 2);
    }
    // Kirin OS は動いている間、準備の状態を 2 秒ごとに時刻だけ書き直す。
    const auto preparation = root.getChildFile ("library/preparation.json");
    const auto beat = [&preparation]
    {
        const auto now = juce::Time::currentTimeMillis();
        hypha::storage::writeText (preparation, "{\"expires_at_ms\":" + juce::String (now + 5000)
            + ",\"phase\":\"idle\",\"songs\":[],\"updated_at_ms\":" + juce::String (now) + "}");
    };
    // 本体は使っていない間も、0.25 秒ごとに同じ値を置き続ける。
    const auto host = [&] (int ms)
    {
        for (int done = 0; done < ms; done += 250)
        {
            if (done % 2000 == 0) beat();
            for (auto& one : all) { one->setMetricObservationEnabled (false); one->setMetricOwnershipLease ({}); (void) one->snapshot(); }
            juce::Thread::sleep (250);
        }
    };
    host (9000);
    const auto reads = ref::referenceTestWorkspaceReads.load();
    const auto before = referenceQuietWakes();
    referenceQuietMark ("quiet-window-begin\n");
    host (10000);
    const auto after = referenceQuietWakes();
    const auto readsInWindow = ref::referenceTestWorkspaceReads.load() - reads;
    referenceQuietMark ("quiet-window-end\n");
    const double perInstance = double (after - before) / 10.0 / instances;
    std::cout << "quiet wakes per instance per second: " << perInstance << std::endl;
    std::cout << "quiet library reads by all roles in 10 s: " << readsInWindow << std::endl;

    // 時刻だけの書き直しは「変わった」にしない。中身が変われば分かる。
    beat();
    const auto mark = ref::preparationMark (preparation);
    juce::Thread::sleep (60);
    beat();
    if (ref::preparationMark (preparation) != mark) { std::cout << "a heartbeat looks like a change" << std::endl; return false; }
    hypha::storage::writeText (preparation, preparation.loadFileAsString().replace ("idle", "working"));
    if (ref::preparationMark (preparation) == mark) { std::cout << "a changed preparation is missed" << std::endl; return false; }

    // 同じ秒に同じ大きさで置き換わっても、一覧の書き替えに気づく。
    {
        const auto other = root.getSiblingFile ("same-second"); other.getChildFile ("library").createDirectory();
        const auto list = other.getChildFile ("library/manifest.json");
        for (int i = 0; i < 4; ++i)
        {
            hypha::storage::writeText (list, "{\"revision\":" + juce::String (i) + "}");
            const auto first = ref::idleLibraryStamp (other, 10000.0 * (2 * i + 1));
            const auto time = list.getLastModificationTime();
            hypha::storage::writeText (list, "{\"revision\":" + juce::String (i + 5) + "}");
            list.setLastModificationTime (time);
            [[maybe_unused]] const bool missed = ref::idleLibraryStamp (other, 10000.0 * (2 * i + 2)) == first;
           #if ! JUCE_WINDOWS // Windows の印は時刻と大きさだけ（番号を読むには file を開く）
            if (missed) { std::cout << "a replaced list is missed" << std::endl; return false; }
           #endif
        }
    }

    const auto manifestFile = root.getChildFile ("library/manifest.json");
    const auto setsFile = root.getChildFile ("library/sets.json");
    auto manifest = juce::JSON::parse (manifestFile);
    auto sets = juce::JSON::parse (setsFile);
    const auto publish = [&] (int revision)
    {
        manifest.getDynamicObject()->setProperty ("revision", revision);
        sets.getDynamicObject()->setProperty ("manifest_revision", revision);
        root.getChildFile ("library/manifests").createDirectory();
        return hypha::storage::writeText (root.getChildFile ("library/manifests/" + juce::String (revision) + ".json"), juce::JSON::toString (manifest))
            && hypha::storage::writeText (manifestFile, juce::JSON::toString (manifest)) && hypha::storage::writeText (setsFile, juce::JSON::toString (sets));
    };
    const auto reflected = [&] (int revision)
    {
        const auto start = juce::Time::getMillisecondCounterHiRes();
        while (juce::Time::getMillisecondCounterHiRes() - start < 5000.0)
        {
            if (all.back()->snapshot().manifestRevision == revision) return juce::Time::getMillisecondCounterHiRes() - start;
            juce::Thread::sleep (100); // the limits below are seconds; asking less often leaves the readers alone
        }
        return 5000.0;
    };
    if (! publish (7)) { std::cout << "publish failed" << std::endl; return false; }
    const double quietMs = reflected (7);
    std::cout << "quiet reflection ms: " << quietMs << std::endl;
    juce::Thread::sleep (7000);
    for (auto& one : all) one->setPresented (true);
    juce::Thread::sleep (200);
    if (! publish (8)) return false;
    const double shownMs = reflected (8);
    std::cout << "presented reflection ms: " << shownMs << std::endl;
    // この試験の Library は音源の欠けた役があり、始めのうちは再試行の読み直しが入る（10 秒に 45 回ほど）。静かになれない役が
    // 本体の定期の置き直しで起き続けると 1,000 回を超える。
    return (before < 0 || perInstance <= 25.0) && readsInWindow <= 75 && quietMs <= 2500.0 && shownMs <= 8000.0;
}

// 引数なし（ctest）と --quiet-count で回す。--quiet-count はここで終わる。
inline bool testReferenceQuiet (int argc, char** argv, const juce::File& sandbox)
{
    const bool only = argc == 2 && juce::String (argv[1]) == "--quiet-count";
    if (argc != 1 && ! only) return false;
    if (! referenceStaysQuiet (sandbox)) { std::cout << "FAIL: unused Reference is not quiet" << std::endl; std::exit (1); }
    if (only) hypha::tests::removeFixtureDirectory (sandbox);
    return only;
}
