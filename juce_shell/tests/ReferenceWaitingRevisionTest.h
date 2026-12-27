#pragma once
#include "TestTemporaryDirectory.h"

static void verifyWaitingTarget (const juce::String& scenario, const juce::File& parent)
{
    require (juce::StringArray { "overwrite", "missing", "unchanged", "replaced", "finished" }.contains (scenario),
             "known waiting scenario");
    const auto sandbox = parent.getChildFile ("waiting-" + scenario);
    require (sandbox.createDirectory().wasOk(), "create waiting song directory");
    const auto queued = sandbox.getChildFile ("mix.wav");
    const auto next = sandbox.getChildFile ("next.wav");
    const auto writeSong = [] (const juce::File& file, int frames, float pitch) {
        juce::AudioBuffer<float> audio (1, frames);
        for (int n = 0; n < frames; ++n)
            audio.setSample (0, n, 0.2f * std::sin (float (n) * pitch));
        juce::WavAudioFormat format;
        auto stream = file.createOutputStream();
        require (stream && stream->setPosition (0) && stream->truncate().wasOk(), "open the WAV for overwrite");
        std::unique_ptr<juce::AudioFormatWriter> writer (format.createWriterFor (stream.release(), 48000, 1, 24, {}, 0));
        require (writer && writer->writeFromAudioSampleBuffer (audio, 0, frames), "write the waiting song");
    };
    writeSong (queued, 48000, 0.13f);
    writeSong (next, 48000, 0.29f);
    const auto stamp = queued.getLastModificationTime();
    require (queued.setLastModificationTime (stamp), "pin the original timestamp");
    const auto measured = ref::measureTargetFile (queued, [] { return false; });
    require (measured.target.valid(), "the original song measures");
    {
        ref::TargetService service;
        ref::TargetCollection full;
        for (int i = 0; i < 16; ++i)
        {
            full.items.push_back (measured.target);
            full.items.back().id = "target-" + juce::String (i);
        }
        service.restore (full);
        const juce::StringArray drops { queued.getFullPathName(), next.getFullPathName() };
        require (service.importFiles (drops) && service.snapshot().waiting == 2, "both songs wait at capacity");
        require (service.importFiles (drops) && service.snapshot().waiting == 2, "the same songs do not queue twice");
        if (scenario == "overwrite") writeSong (queued, 96000, 0.37f);
        else if (scenario == "missing") require (queued.deleteFile(), "remove the waiting song");
        else if (scenario == "replaced")
        {
            const auto other = sandbox.getChildFile ("other.wav");
            require (next.copyFileTo (other) && other.setLastModificationTime (stamp)
                     && other.getSize() == queued.getSize() && other.getLastModificationTime() == queued.getLastModificationTime()
                     && other.replaceFileIn (queued), "replace with a different song of the same size and date");
        }
        else if (scenario == "finished")
            service.setBeforePublishForTest ([&] { if (queued.existsAsFile()) require (queued.deleteFile(), "remove after decoding"); });
        require (service.remove (full.items.front().id) && service.waitUntilIdle (30000), "release one slot");
        const auto result = service.snapshot();
        require (! result.measuring && result.collection.items.size() == 16, "exactly one item fills the slot");
        const auto& last = result.collection.items.back();
        if (scenario == "unchanged")
        {
            require (result.waiting == 1 && result.showingQueue && last.name == "mix"
                     && last.spectrum.medianDb == measured.target.spectrum.medianDb, "the original is registered first");
            require (service.cancel() && service.snapshot().waiting == 0 && service.remove (last.id)
                     && service.snapshot().collection.items.size() == 15, "CANCEL prevents the next registration");
        }
        else
        {
            require (last.name == "next" && result.waiting == 0, "skip the changed song and resume the next drop");
            const bool gone = scenario == "missing" || scenario == "finished";
            require (result.issue == (gone ? "Song file not confirmed. Target skipped. Check access, then drop it again."
                                           : "Song file changed. Target skipped. Drop the song again."),
                     "a changed song and one that cannot be read are told apart");
        }
    }
    require (hypha::tests::removeFixtureDirectory (sandbox), "waiting target fixtures removed");
}

bool runWaitingTargetTest (int argc, char** argv)
{
    if (argc != 3 || juce::String (argv[1]) != "--waiting-target") return false;
    const auto sandbox = hypha::tests::temporaryParent().getNonexistentChildFile ("ref", {}, false);
    verifyWaitingTarget (argv[2], sandbox);
    require (hypha::tests::removeFixtureDirectory (sandbox), "remove the waiting test directory");
    return true;
}
