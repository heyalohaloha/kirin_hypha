#pragma once
// 本数を多く挿した時の processBlock 1 回の thread CPU 時間を測る台（普段は動かない。--audio-cost <pre|post|pair> [秒]）。
// 製品の processor を 50 個（pair は 25 組）作り、窓なし・48 kHz・512・stereo・32 bit で、鳴っている曲のような音を順に回す。
// 出力が入力と bit 同一かも毎回照らす。画面も DAW も触らない。
#include "TestProcessorStorage.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <iostream>
#include <memory>
#include <numeric>
#include <thread>
#include <vector>
#if ! JUCE_WINDOWS
 #include <time.h>
 #include <unistd.h>
#endif
#if JUCE_MAC
 #include <pthread/qos.h>
#endif

namespace hypha::tests
{
class AudioCostRunner final : private juce::Timer
{
    using Processor = KirinHyphaProcessorBase;
    using Steady = std::chrono::steady_clock;
    static constexpr int frames = 512, instances = 50;

    struct Host final : juce::AudioPlayHead
    {
        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo p;
            p.setIsPlaying (playing);
            p.setTimeInSamples (position);
            p.setTimeInSeconds (static_cast<double> (position) / 48000);
            p.setBpm (120.0);
            p.setPpqPosition (static_cast<double> (position) / 24000);
            p.setKirinAuxiliaryClockSource (1);
            p.setKirinAuxiliaryClockSamples (position);
            p.setKirinVst3TransportContextPresent (true);
            p.setKirinVst3StopContextPresent (true);
            return p;
        }
        std::int64_t position = 0;
        bool playing = false;
    };

public:
    AudioCostRunner (const juce::String& modeIn, int secondsIn) : mode (modeIn), seconds (secondsIn)
    {
        const bool paired = mode == "pair";
        for (int i = 0; i < instances; ++i)
        {
            const auto role = mode == "pre" ? Processor::Role::Pre : mode == "post" ? Processor::Role::Post
                            : i % 2 == 0 ? Processor::Role::Pre : Processor::Role::Post;
            juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_VST3);
            auto one = std::make_unique<Processor> (role);
            auto layout = one->getBusesLayout();
            layout.inputBuses.set (0, juce::AudioChannelSet::stereo());
            layout.outputBuses.set (0, juce::AudioChannelSet::stereo());
            if (! one->setBusesLayout (layout)) fail ("stereo layout");
            one->setPlayHead (&host);
            prepareFixtureProcessor (*one, 48000, frames);
            all.push_back (std::move (one));
            roles.push_back (role);
        }
        connected.assign (paired ? instances / 2 : 0, false);
        const auto reserve = static_cast<std::size_t> (seconds) * 48000 / frames * instances + instances;
        preUs.reserve (reserve); postUs.reserve (reserve);
        makeMusic();
        audio = std::thread ([this] { process(); });
        startTimer (50);
    }
    ~AudioCostRunner() override { stopTimer(); running.store (false); if (audio.joinable()) audio.join(); }
    bool passed = false;
    int activeProcessors = 0, pairedPosts = 0;

private:
    static void fail (const char* why) { std::cout << "audio cost FAIL: " << why << std::endl; std::exit (1); }

    // 4 秒の曲のような音：低音・和音・打ち込み風の当たり・雑音。左右は少し違う。
    void makeMusic()
    {
        music.setSize (2, 48000 * 4);
        std::uint32_t seed = 12345;
        for (int f = 0; f < music.getNumSamples(); ++f)
        {
            const double t = f / 48000.0, beat = std::fmod (t, 0.5);
            const double hit = std::exp (-beat * 28.0);
            seed = seed * 1664525u + 1013904223u;
            const double noise = (static_cast<double> (seed >> 8) / 16777216.0 - 0.5) * 2.0;
            const double body = 0.18 * std::sin (6.283185307 * 55.0 * t) + 0.09 * std::sin (6.283185307 * 220.0 * t)
                              + 0.06 * std::sin (6.283185307 * 277.2 * t) + 0.05 * std::sin (6.283185307 * 1318.5 * t);
            music.setSample (0, f, static_cast<float> (body + 0.35 * hit * noise + 0.01 * noise));
            music.setSample (1, f, static_cast<float> (0.9 * body + 0.3 * hit * noise - 0.012 * noise));
        }
    }

    static std::uint64_t cpuNanos()
    {
       #if JUCE_WINDOWS
        return static_cast<std::uint64_t> (std::chrono::duration_cast<std::chrono::nanoseconds> (
            Steady::now().time_since_epoch()).count());
       #else
        timespec t {};
        clock_gettime (CLOCK_THREAD_CPUTIME_ID, &t);
        return static_cast<std::uint64_t> (t.tv_sec) * 1'000'000'000u + static_cast<std::uint64_t> (t.tv_nsec);
       #endif
    }

    void timerCallback() override
    {
        if (Steady::now() - began > std::chrono::seconds (240 + seconds * 3)) fail ("timed out");
        if (stage == 0)
        {
            for (auto& one : all) if (! fixtureStorageReady (*one)) return;
            stage = 1;
        }
        else if (stage == 1)
        {
            bool complete = true;
            for (std::size_t i = 0; i < connected.size(); ++i)
            {
                if (connected[i]) continue;
                connected[i] = all[2 * i + 1]->setPairCandidate (all[2 * i]->instanceId(), {});
                complete = complete && connected[i];
            }
            if (! complete) return;
            stage = 2;
        }
        else if (stage == 2)
        {
            for (std::size_t i = 0; i < connected.size(); ++i)
                if (all[2 * i + 1]->pairStatus() != KIRIN_PAIR_STATUS_PAIRED) return;
            play.store (true);
            playedAt = Steady::now();
            stage = 3;
        }
        else if (stage == 3)
        {
            if (Steady::now() - playedAt < std::chrono::seconds (4)) return;
            measure.store (true);
            stage = 4;
        }
        else if (stage == 4 && done.load())
        {
            stopTimer();
            // 測りが本当に動いている形だったか：止める前に、測定中（Active）の数と組の数を読む。
            for (std::size_t i = 0; i < all.size(); ++i)
                if (all[i]->signalStateLive() == KIRIN_SIGNAL_STATE_ACTIVE) ++activeProcessors;
            for (std::size_t i = 0; i < connected.size(); ++i)
                if (all[2 * i + 1]->pairStatus() == KIRIN_PAIR_STATUS_PAIRED) ++pairedPosts;
            running.store (false);
            audio.join();
            report();
            juce::MessageManager::getInstance()->stopDispatchLoop();
        }
    }

    void process()
    {
       #if JUCE_MAC
        pthread_set_qos_class_self_np (QOS_CLASS_USER_INTERACTIVE, 0);
       #endif
        juce::AudioBuffer<float> buffer (2, frames);
        juce::MidiBuffer midi;
        auto next = Steady::now();
        std::int64_t measuredFrames = 0;
        int read = 0;
        while (running.load())
        {
            host.playing = play.load();
            const bool sampling = measure.load() && ! done.load();
            for (std::size_t i = 0; i < all.size(); ++i)
            {
                for (int c = 0; c < 2; ++c) buffer.copyFrom (c, 0, music, c, read, frames);
                const auto start = cpuNanos();
                all[i]->processBlock (buffer, midi);
                const auto spent = static_cast<double> (cpuNanos() - start) / 1000.0;
                for (int c = 0; c < 2; ++c)
                    if (std::memcmp (buffer.getReadPointer (c), music.getReadPointer (c, read), sizeof (float) * frames) != 0)
                        ++mismatches;
                if (sampling) (roles[i] == Processor::Role::Pre ? preUs : postUs).push_back (spent);
            }
            if (host.playing)
            {
                host.position += frames;
                read = (read + frames) % music.getNumSamples();
            }
            if (sampling)
            {
                measuredFrames += frames;
                if (measuredFrames >= static_cast<std::int64_t> (seconds) * 48000) done.store (true);
            }
            next += std::chrono::nanoseconds (static_cast<long long> (frames) * 1'000'000'000 / 48000);
            if (next > Steady::now()) std::this_thread::sleep_until (next);
            else { if (sampling) ++lateRounds; next = Steady::now(); }
        }
    }

    void line (const char* role, std::vector<double>& v)
    {
        if (v.empty()) return;
        std::sort (v.begin(), v.end());
        std::cout << "audio-cost mode=" << mode << " role=" << role << " calls=" << v.size()
                  << " median_us=" << v[v.size() / 2] << " p95_us=" << v[v.size() * 95 / 100]
                  << " mean_us=" << std::accumulate (v.begin(), v.end(), 0.0) / static_cast<double> (v.size())
                  << " p99_us=" << v[v.size() * 99 / 100] << " max_us=" << v.back() << std::endl;
    }
    void report()
    {
        line ("PRE", preUs);
        line ("POST", postUs);
        std::cout << "audio-cost mode=" << mode << " active=" << activeProcessors << "/" << all.size()
                  << " paired_posts=" << pairedPosts << "/" << connected.size()
                  << " mismatched_buffers=" << mismatches << " late_rounds=" << lateRounds << std::endl;
        passed = mismatches == 0;
    }

    juce::String mode;
    int seconds, stage = 0;
    Host host;
    juce::AudioBuffer<float> music;
    std::vector<std::unique_ptr<Processor>> all;
    std::vector<Processor::Role> roles;
    std::vector<bool> connected;
    std::vector<double> preUs, postUs;
    std::uint64_t mismatches = 0, lateRounds = 0;
    std::atomic<bool> running { true }, play { false }, measure { false }, done { false };
    Steady::time_point began = Steady::now(), playedAt;
    std::thread audio;
};
}
