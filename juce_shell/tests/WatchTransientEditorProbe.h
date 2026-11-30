#pragma once

#include "../src/HyphaWatchPermissionDescription.h"
#include "../src/HyphaPreferenceFileLock.h"
#include "EditorProductChecks.h"
#include <cstring>

namespace hypha::tests::editor_product
{
struct PaintWatchTransient
{
    using Type = void (KirinHyphaEditor::*) (hypha::watch::ViewCodes, std::uint8_t);
    friend Type privateMember (PaintWatchTransient);
};
template struct PrivateAccess<PaintWatchTransient, &KirinHyphaEditor::paintWatchTransient>;
struct ReadWatchTransient
{
    using Type = hypha::watch::ViewCodes (KirinHyphaEditor::*) (bool&);
    friend Type privateMember (ReadWatchTransient);
};
template struct PrivateAccess<ReadWatchTransient, &KirinHyphaEditor::readWatchView>;

struct TransientHostChanges final : juce::AudioProcessorListener
{
    unsigned changes = 0;
    void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override { ++changes; }
    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override { ++changes; }
};

inline void verifyWatchPermissionDescription()
{
    for (const auto language : { hypha::i18n::Language::english, hypha::i18n::Language::japanese })
    {
        const hypha::i18n::ScopedLanguage scope (language);
        for (const auto size : hypha::observatory::sizePresets)
            for (const auto* source : { "Pages change here only when you press Open in Hypha in Kirin OS.",
                                       "Project settings stay as they are." })
            {
                const auto text = hypha::i18n::tr (source);
                if (language == hypha::i18n::Language::japanese)
                    require (text != source, "permission description uses the existing Japanese translation");
                hypha::watch::PermissionDescription row (text, hypha::presentation::forEditor (size.width, size.height));
                int width = 0, height = 0;
                row.getIdealSize (width, height);
                row.setBounds (0, 0, width, height);
                const auto layout = row.layoutFor (width);
                const auto geometry = juce::String (language == hypha::i18n::Language::japanese ? "ja" : "en")
                    + " editor=" + juce::String (size.width) + " row=" + juce::String (width) + "x" + juce::String (height)
                    + " layout=" + juce::String (layout.getWidth(), 3) + "x" + juce::String (layout.getHeight(), 3)
                    + " lines=" + juce::String (layout.getNumLines()) + " text=" + text;
                require (layout.getNumLines() > 0 && layout.getWidth() <= width - 20.0f
                             && layout.getHeight() <= height - 8.0f,
                         ("full permission prose fits the measured popup width and height; " + geometry).toRawUTF8());
                int start = text.length(), end = 0, runs = 0;
                for (int index = 0; index < layout.getNumLines(); ++index)
                {
                    const auto& line = layout.getLine (index);
                    start = juce::jmin (start, line.stringRange.getStart());
                    end = juce::jmax (end, line.stringRange.getEnd());
                    for (const auto* run : line.runs)
                    {
                        if (run->glyphs.isEmpty()) continue;
                        require (run->font.getHeight() >= 12.0f,
                            ("permission prose has a glyph run below 12px; face=" + run->font.getTypefaceName()
                             + " px=" + juce::String (run->font.getHeight(), 4) + "; " + geometry).toRawUTF8());
                        ++runs;
                    }
                }
                require (start == 0 && end == text.length() && runs > 0 && row.getTitle() == text
                         && ! row.getWantsKeyboardFocus(), "the complete permission copy stays readable and non-actionable");
                juce::Image image (juce::Image::ARGB, width, height, true);
                juce::Graphics g (image);
                row.paint (g);
            }
    }
    std::cout << "WATCH_PERMISSION_DESC_CASES=20\n";
}

inline void verifyWatchPermissionLease (const juce::File& fixtureFile)
{
   #if JUCE_MAC
    using namespace hypha::ui_preferences;
    const auto set = [&] (const char* value) { return write (fixtureFile, watchViewKey, value); };
    require (set ("off"), "isolated permission initially OFF");
    std::shared_ptr<const WatchPermissionStamp> denied;
    require (! holdWatchPermission (denied), "explicit OFF gives no permission lease");
    require (set ("on"), "isolated ordinary preference writer turns permission ON");
    std::shared_ptr<const WatchPermissionStamp> original;
    require (static_cast<bool> (holdWatchPermission (original)) && original != nullptr,
             "explicit ON pins the existing owned preference object");
    require (static_cast<bool> (holdWatchPermission (original)), "the unchanged live file is admitted again");
    {
        FileLock writer (fixtureFile);
        require (writer.acquired(), "ordinary fixture writer owns the existing lock");
        require (! holdWatchPermission (original), "read admission fails closed instead of waiting for the writer");
    }
    require (set ("off") && set ("on"), "ordinary fixture writer replaces preferences twice");
    require (! holdWatchPermission (original), "old pinned permission is not recognized after replacement");
    std::shared_ptr<const WatchPermissionStamp> current;
    require (static_cast<bool> (holdWatchPermission (current)), "fresh consent pins the current replacement independently");
    require (set ("off"), "local test exits with permission OFF");
   #else
    juce::ignoreUnused (fixtureFile);
   #endif
}

inline void verifyWatchTransientEditor (const juce::File& sandbox)
{
    verifyWatchPermissionDescription();
    using hypha::watch::ViewCodes;
    const auto preferences = hypha::ui_preferences::defaultFile();
    require (preferences.isAChildOf (sandbox), "Watch test must never inspect real preferences");
    const auto& fixtureFile = preferences;
    verifyWatchPermissionLease (fixtureFile);
    require (hypha::ui_preferences::write (preferences, "watch-transient-fixture", "fixture-only"),
             "Watch test fixture owns its separate bytes");
    juce::MemoryBlock prefBefore;
    require (preferences.loadFileAsData (prefBefore), "read loaded fixture preference bytes");

    Processor processor (Processor::Role::Post);
    prepareFixtureProcessor (processor, 48000, 64);
    auto editor = std::unique_ptr<KirinHyphaEditor> (static_cast<KirinHyphaEditor*> (processor.createEditor()));
    require (editor != nullptr, "synthetic editor exists");
    processor.setObservatoryDomainPreference (0);
    processor.setObservatoryTargetPreference (0);
    processor.setObservatoryTimeRangePreference (0);
    bool blind = false;
    const auto actual = [&] { return ((*editor).*privateMember (ReadWatchTransient {})) (blind); };
    const auto base = actual();
    require (base == ViewCodes { 1, 1, 1, 0 }, "synthetic editor starts on actual LEVEL");
    juce::MemoryBlock before;
    processor.getStateInformation (before);
    const auto pair = processor.pairStatus();
    const auto keep = processor.keepPhase();
    const auto record = processor.isRecording();
    const auto verifyAudio = [&] {
        juce::AudioBuffer<float> audio (2, 64), expected (2, 64);
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < 64; ++i)
                audio.setSample (ch, i, static_cast<float> ((i % 13) - 6) * (ch == 0 ? 0.03f : -0.02f));
        for (int ch = 0; ch < 2; ++ch) expected.copyFrom (ch, 0, audio, ch, 0, 64);
        juce::MidiBuffer midi;
        processor.processBlock (audio, midi); // only a synthetic processor, no system audio host
        for (int ch = 0; ch < 2; ++ch)
            require (std::memcmp (expected.getReadPointer (ch), audio.getReadPointer (ch), 64 * sizeof (float)) == 0,
                     "ordinary POST PCM is bit-identical while the test paints a transient");
    };
    verifyAudio();
    TransientHostChanges notifications;
    processor.addListener (&notifications);
    for (int i = 0; i < 100; ++i)
    {
        const bool history = i % 2 == 0;
        const auto rendered = history ? ViewCodes { 2, 3, 1, 2 } : base;
        ((*editor).*privateMember (PaintWatchTransient {})) (rendered, history ? 1 : 0);
        require (actual() == rendered && !blind, "read back real editor page and range, not the request");
        juce::MemoryBlock after;
        processor.getStateInformation (after);
        require (before == after && notifications.changes == 0, "watch paint must not change any XML or notify host");
        require (processor.pairStatus() == pair && processor.keepPhase() == keep && processor.isRecording() == record,
                 "watch paint must not change the pair or Keep/Record");
        verifyAudio();
    }
    processor.removeListener (&notifications);

    juce::MemoryBlock prefAfter;
    require (preferences.loadFileAsData (prefAfter) && prefBefore == prefAfter,
             "the existing local preference file's bytes must not change");
    editor.reset();
    processor.releaseResources();
}
}
