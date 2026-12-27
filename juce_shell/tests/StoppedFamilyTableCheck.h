#pragma once
// 2026-12-25：DAW × 形式 × OS の全部の組で、停止中の測定の案内が行き止まりにならない事を表で回す。
// 許可の行（crates/kirin_measure の APPROVED_FAMILIES）を足し忘れる・消すと、下の expected と合わず落ちる。
#include "ActionRefusalCheck.h"
#include "../src/HyphaMeasurePreGuided.h"
#include "../src/measure/MeasureLayout.h"
#include "../src/signal/ProductSignalTypes.h"
#include <cstring>
#include <set>

extern "C" std::uint8_t kirin_hypha_product_family_copy_state_v1 (const std::uint8_t*, std::uint32_t) noexcept;

namespace hypha::tests::editor_product
{
inline void collectButtonTexts (const juce::Component& from, std::set<juce::String>& out)
{
    if (const auto* button = dynamic_cast<const juce::Button*> (&from)) out.insert (button->getButtonText());
    for (const auto* child : from.getChildren()) collectButtonTexts (*child, out);
}

// KIRIN_REASON_PICTURES が folder を指す時だけ、使えない DAW の面を書き出す。
inline void writeUnavailablePictures()
{
    const auto folder = juce::SystemStats::getEnvironmentVariable ("KIRIN_REASON_PICTURES", {});
    if (folder.isEmpty()) return;
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        const auto chosen = i18n::ScopedLanguage (language);
        for (const int width : { 300, 900 })
            for (const int mode : { 0, 2 })
            {
                auto view = std::make_unique<observatory::View> (observatory::Role::post);
                view->setVisible (true);
                view->setSize (width, width * 2 / 3);
                view->setDomain (observatory::Domain::measure);
                view->restoreMeasureMode (static_cast<unsigned> (mode));
                view->setMeasurePath (true, false, true);
                view->onSignalRequest = [] (bool, auto, auto) {};
                view->onMeasureRequest = [] (const auto&) { return false; };
                view->setSignalControls (1, false, "BLOCKED ADMISSION", true);
                const auto file = juce::File (folder).getChildFile (juce::String ("unavailable-")
                    + (language == i18n::Language::japanese ? "ja-" : "en-") + (mode == 0 ? "auto-" : "signal-")
                    + juce::String (width) + ".png");
                file.deleteFile();
                if (auto stream = file.createOutputStream())
                    juce::PNGImageFormat().writeImageToStream (view->createComponentSnapshot (view->getLocalBounds()), *stream);
            }
    }
}

inline void verifyStoppedFamilyTable()
{
    writeUnavailablePictures();
    using measure_face::MeasureLayout;
    struct Daw { const char* name; bool windows; const char* executable; const char* startsWith; }; // startsWith: 始められる形式（空白で並べる）
    constexpr Daw daws[] {
        { "Logic Pro", false, "Logic Pro", "AU" },      { "REAPER", false, "REAPER", "VST3" },
        { "Studio Pro", false, "Studio Pro", "AU VST3" },      { "Cubase", false, "Cubase 15", "" },
        { "Pro Tools", false, "Pro Tools", "AAX" },     { "Live", false, "Live", "VST3" },
        { "Bitwig", false, "BitwigPluginHost-ARM64-NEON", "VST3" },
        { "Cubase", true, "Cubase15", "VST3" },         { "Sonar", true, "Sonar", "VST3" },
        { "Cakewalk", true, "Cakewalk", "VST3" },       { "REAPER", true, "reaper", "VST3" },
        { "Studio Pro", true, "Studio Pro", "VST3" },       { "Pro Tools", true, "ProTools", "AAX" },
        { "Live", true, "Ableton Live 12 Suite", "" },  { "Bitwig", true, "BitwigPluginHost-X64-SSE41", "" } };
    constexpr const char* formats[] { "AU", "VST3", "AAX" }; // HostEvidence の wrapper は 1・2・3

    // (c) 案内の中の名（SOUND・APP）は、画面の釦の字にある。
    std::set<juce::String> buttons;
    {
        juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_VST3);
        auto owner = std::make_unique<Processor> (Processor::Role::Post);
        hypha::tests::prepareFixtureProcessor (*owner, 48'000, 960);
        std::unique_ptr<juce::AudioProcessorEditor> editor (owner->createEditorIfNeeded());
        require (editor != nullptr, "the shipping editor opens for the family table");
        collectButtonTexts (*editor, buttons);
        editor.reset();
    }

    for (const auto& daw : daws)
        for (int format = 0; format < 3; ++format)
        {
            const juce::String at = juce::String (daw.name) + " " + formats[format] + (daw.windows ? " Windows" : " Mac");
            signal_product::HostEvidence host {};
            const auto put = [] (char* to, const char* from) { std::memcpy (to, from, std::strlen (from)); };
            put (host.os, daw.windows ? "Windows 26100" : "macOS 24G84");
            put (host.arch, daw.windows ? "x86_64" : "arm64");
            put (host.executable, daw.executable);
            put (host.version, "1.0.0");
            host.wrapper = static_cast<std::uint8_t> (format + 1);
            const auto state = kirin_hypha_product_family_copy_state_v1 (
                reinterpret_cast<const std::uint8_t*> (&host), static_cast<std::uint32_t> (sizeof (host)));
            // (a) 許可の行の有無と、画面の始められる／始められないが合う。
            const bool expected = juce::String (daw.startsWith).contains (formats[format]);
            require (state == (expected ? 1 : 2), ("the permission row matches the table: " + at).toRawUTF8());
            const bool cannotStart = measure_face::substituteUnverifiedStoppedCopy (state == 2, true, "BLOCKED ADMISSION");
            require (cannotStart == ! expected, ("the screen agrees with the row: " + at).toRawUTF8());
            // (d) PRE が 0・1・2 以上の 3 通りで、次に押す物が 1 つに決まる。
            for (const int pre : { 0, 1, 2 })
            {
                const juce::String guided = measure_face::preGuideOffersChoice (pre, true)
                    ? "BLOCKED NO PRE CHOSEN" : "BLOCKED NO PRE FOUND";
                const bool replaced = measure_face::substituteUnverifiedStoppedCopy (state == 2, true, guided.toStdString());
                require (replaced == ! expected, ("no PRE step on a DAW that cannot start: " + at).toRawUTF8());
                require (guided == (pre == 0 ? "BLOCKED NO PRE FOUND" : "BLOCKED NO PRE CHOSEN"),
                         ("one next step by the number of PRE: " + at).toRawUTF8());
                for (const auto language : { i18n::Language::english, i18n::Language::japanese })
                {
                    const auto chosen = i18n::ScopedLanguage (language);
                    const auto text = i18n::tr (MeasureLayout::blockText (
                        replaced ? juce::String (measure_face::unverifiedStoppedCopy) : guided));
                    // (b) 文は空でなく、もう一方の OS の名を含まない。
                    require (text.isNotEmpty() && ! text.startsWith ("BLOCKED "), ("a sentence: " + at).toRawUTF8());
                    require (daw.windows ? ! (text.contains ("Mac") || text.contains ("macOS")) : ! text.contains ("Windows"),
                             ("no other OS in the sentence: " + at).toRawUTF8());
                    if (replaced)
                        for (const auto* name : { "SOUND", "APP" })
                            require (text.contains (name) && buttons.count (name) != 0,
                                     ("a named button exists: " + at + " " + name).toRawUTF8());
                }
            }
        }
}
}
