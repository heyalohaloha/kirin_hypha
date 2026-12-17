#pragma once
#include <juce_audio_formats/juce_audio_formats.h>
#include "ReferenceVisualTimeline.h"
#include "ReferenceDynamicsRange.h"
#include "ReferenceAnalysis.h"
#include "ReferenceBoardObservation.h"
#include "ReferenceBoardRenderProof.h"
#include <array>
#include <functional>
namespace hypha::reference_audition
{
class TargetPeakWindow;
class VisualObservation final : private juce::Thread
{
public:
    using Binding = std::function<VisualBinding()>;
    explicit VisualObservation (Binding, std::shared_ptr<ReferenceAnalysis> = std::make_shared<ReferenceAnalysis>());
    ~VisualObservation() override;
    void configure (double sampleRate, int channels);
    void setPresented (bool);
    static constexpr size_t inputQueueBytes() { return sizeof(Block)*queueSize; }
    bool pendingInput() const noexcept { return readIndex.load()!=writeIndex.load(); }
    // 受け口が満ちて渡せなかった塊の数（enqueue を呼ぶスレッドが読む。試験と診断のため）。
    std::uint64_t droppedBlocks() const noexcept { return rtDiscontinuity; }
    // Non-RT admission transfer. Neither method waits for source reads.
    void pauseAdmission();
    void resumeObservation();
    std::uint64_t inputGeneration() const noexcept { return accepting.load(std::memory_order_acquire) ? generation.load(std::memory_order_acquire) : 0; }
    void enqueue(const float*, int, int, std::int64_t, std::uint64_t, std::uint64_t) noexcept;
    std::shared_ptr<const VisualTimeline> snapshot() const;
    std::shared_ptr<const ReferenceWatchMeterReceipt> watchMeters(const VisualTimeline&) const noexcept;
    // These calls are on the same RT producer, before A and after rendering.
    void beginBoardRecord (int clock) noexcept;
    void finishBoardRecord (BoardRenderedGain, int slot, std::int64_t host) noexcept;
    bool boardRecordOpen() const noexcept { return rtBoardClock != 0; }
    // A の窓（図の A の線の測定）を捨てる。メーターは観測スレッドだけが触るので、頼むだけで次の周回で捨てる。そのとき
    // 受け口に残っている塊（操作の前の音）も A の線に入れない。V の比較・指紋・範囲の帯の測定は止めない。
    void resetAWindow() { aWindowResets.fetch_add (1, std::memory_order_release); notify(); }
private:
    struct Block
    {
        std::array<float, 512> pcm {};
        std::int64_t position = 0;
        std::uint64_t generation = 0, discontinuity = 0, boardOverflowEpoch = 0;
        int frames = 0, channels = 0;
        float boardGain = 0.0f;
        BoardRenderStamp boardStamp {};
    };
    static constexpr size_t queueSize = 480;
    static_assert (sizeof (Block) * queueSize <= 1024 * 1024, "Display queue budget");
    std::unique_ptr<std::array<Block, queueSize>> queue = std::make_unique<std::array<Block, queueSize>>();
    std::atomic<size_t> writeIndex { 0 }, readIndex { 0 };
    std::atomic<bool> accepting { false };
    std::atomic<bool> boardWanted { false }; // optional X metering, independent of ordinary A/Reference drawing
    std::atomic<std::uint64_t> boardOverflowEpoch { 0 };
    std::uint64_t workerBoardOverflowEpoch = 0; // Observer only; queued pre-overflow blocks cannot renew C.
    size_t rtBoardBegin = 0, rtBoardEnd = 0;
    int rtBoardClock = 0; // Staging fields belong only to the existing producer.
    bool rtBoardBatchDropped = false;
    std::atomic<std::uint64_t> generation { 1 };
    std::atomic<std::uint64_t> aWindowResets { 0 }, formatChanges { 0 };
    std::uint64_t formatChangesDone = 0;  // 観測スレッドだけ
    std::uint64_t aWindowResetsDone = 0;  // ここから 3 つは観測スレッドだけ
    size_t aWindowBoundary = 0;           // 読みがここへ届くまでの塊は操作の前の音
    bool aWindowCatchingUp = false;
    std::uint64_t rtDiscontinuity = 0;
    mutable juce::CriticalSection controlLock, snapshotLock;
    bool presented = false, paused = false;
    int configuredRate = 0, configuredChannels = 0;  // controlLock
    int runRate = 0, runChannels = 0;  // 観測スレッドだけ：周期の頭で controlLock の中から写した値
    std::shared_ptr<ReferenceAnalysis> analysis;
    ReferenceAnalysis::Lease admission;
    Binding binding;
    const std::uint64_t boardOwner;
    VisualTimeline timeline;
    std::shared_ptr<const ReferenceWatchMeterReceipt> lastWatchMeters; // worker-only, kept through withdrawal
    std::shared_ptr<const VisualTimeline> published;
    std::unique_ptr<juce::AudioFormatReader> reader;
    juce::AudioFormatManager formats;
    juce::AudioBuffer<float> bAudio, scratch;
    std::array<float, 512> bPcm {};
    KirinReferenceVisualMeter* aMeter = nullptr;
    KirinReferenceVisualMeter* bMeter = nullptr;
    KirinSpectrumMeter kirinMeter;        // A を Kirin OS の Cue と同じ定義で
    ASongMeter aSongMeter;                // C の SONG の A（kirinMeter と同じフレームを DAW の位置ごとに。RESET で消す）
    std::uint64_t aSongRevision = 0;      // 最後に集計した aSongMeter の revision
    double aSongNextMs = 0.0;             // 次に集計してよい時刻（長い曲の集計を 1 秒に 1 回まで）
    std::unique_ptr<TargetPeakWindow> targetPeaks;         // Numeric window edges only; existing A meters are unchanged.
    KirinSpectrumMeter pairAMeter, pairVMeter; // 位置合わせで対応した A と V（同じフレーム）
    KirinFingerprintMeter printMeter;     // A の Kirin 指紋（直近 30 秒）
    DynamicsTicks aTickMeter { 6000 };              // 範囲の帯：A の 100 ms の bin（Kirin OS の区間の値と同じ定義）
    DynamicsTicks pairATicks { 300 }, pairVTicks { 300 }; // V の画面：同じ区間の A と V（直近 30 秒）
    std::int64_t printEndSample = -1;
    std::int64_t pairKirinExpected = -1;
    std::int64_t kirinExpected = -1;
    std::uint64_t kirinDiscontinuity = 0;
    std::int64_t expected = -1;
    std::uint64_t previousDiscontinuity = 0;
    bool completeBin = false, measuring = false, dirty = true;
    void run() override;
    void clearMeters();
    bool resetMeters();
    void consumePair (const Block&, ReferenceBoardObservation&, const ReferenceAnalysis::Lease&);
    void refreshWatchMeters(const ReferenceBoardObservation&, bool, double);
    void consumeKirin (const Block&, int rate);
    void publish();
};
}
