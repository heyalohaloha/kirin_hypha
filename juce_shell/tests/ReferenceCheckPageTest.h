#pragma once
// C（CHECK）の画面（300%）。CHECK SET・Check の選択欄（CHECK セットの順）・曲・Cue・MATCH、
// 見比べ（Cue 対 A の同じ長さの直近、同じ音量）、4 帯域の要約、Cue の時間軸。200% は今までの選択欄。
#include "ReferenceGuideContractTest.h"
#include "ReferenceHoverHelpTest.h"
#include "ReferenceCrestMarkerUiTest.h"
#include "../src/HyphaReferenceCueSummary.h"
#include "../src/HyphaReferenceRuntimeView.h"
#include "../src/HyphaReferenceVersionPage.h"
namespace hypha::tests
{
inline std::shared_ptr<reference_audition::KirinSpectrumWindow> kirinWindow (float tilt, std::array<double, 4> balance, int frames)
{
    auto window = std::make_shared<reference_audition::KirinSpectrumWindow>();
    for (int band = 0; band < 64; ++band)
    {
        window->centersHz.push_back (20.0 * std::pow (1'000.0, band / 63.0));
        const auto level = -30.0f - 0.6f * static_cast<float> (band) + tilt * static_cast<float> (band) / 63.0f;
        window->medianDb.push_back (level);
        window->p10Db.push_back (level - 4.0f);
        window->p90Db.push_back (level + 4.0f);
    }
    window->balanceDb = balance;
    window->frames = window->wantedFrames = frames;
    return window;
}

// 2026-10-05：Kirin OS の工場
// 出荷のセットは 6 項目までの 9 つ。300% で、どのセットも名前を順位まで CHECK SET の欄に出し、Check の
// タブは 1 段に収まる（両言語）。工場出荷の名前は英語のまま出す（簡単な英語は訳さない）。
inline void verifyFactoryCheckSetsFit()
{
    using namespace reference_guide_contract;
    const std::vector<std::pair<const char*, std::vector<const char*>>> sets {
        { "Quick Reference", { "Low end", "Dynamics", "Vocal balance", "Tone", "Stereo" } },
        { "Recording", { "Tone", "Performance dynamics", "Transient", "Pitch and timing" } },
        { "Recording Room", { "Room", "Noise", "Bleed" } },
        { "Arrangement", { "Instrumentation and roles", "Frequency space", "Density", "Layering" } },
        { "Arrangement Flow", { "Groove", "Space", "Energy curve", "Hook" } },
        { "MIX", { "Balance", "Kick and bass", "Vocal balance", "Midrange", "High end" } },
        { "MIX Space", { "Punch", "Width", "Depth", "Effects", "Compression", "Mono" } },
        { "Mastering", { "Balance", "Loudness", "True Peak", "Dynamics" } },
        { "Mastering Context", { "Stereo and phase", "Low-end consistency", "Section difference", "Album context" } },
    };
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage scoped (language);
        for (const auto& [name, labels] : sets)
        {
            auto state = named ("ready");
            state.separateComparisons = true;
            state.comparisonSlot = 2;
            state.comparisonMode = "loudness_match";
            state.checks.clear();
            for (const auto* label : labels)
                state.checks.push_back ({ juce::String (label) + "/cand-1", juce::String (label) + "  /  Song 1" });
            state.checkId = state.checks.front().id;
            // 選べるセットが 1 つなら欄ではなく読むだけの文字になるので、順位つきで 3 つ並べる（「1 / 3」）。
            state.presets = { { "set", juce::String (name) + "   1 / 3" }, { "two", "Quick Reference   2 / 3" },
                              { "three", "MIX   3 / 3" } };
            state.presetId = "set";
            reference_ui::Component panel;
            panel.setVisible (true);
            panel.setPresentationContext (presentation::forEditor (900, 600));
            panel.setSize (888, 470);
            panel.setState (state);
            auto* box = dynamic_cast<juce::ComboBox*> (panel.findChildWithID ("reference-preset"));
            auto* choice = dynamic_cast<juce::ComboBox*> (panel.findChildWithID ("reference-check-choice"));
            require (box && choice && box->isVisible(), "C owns the CHECK SET and Check selector");
            require (choice->getNumItems() == static_cast<int> (labels.size()), "every Check is in the selector");
            for (int index = 0; index < choice->getNumItems(); ++index)
                require (choice->getItemText (index) == labels[static_cast<size_t> (index)], "the selector retains every full Check name in order");
            const auto shown = box->getText();
            require (shown.endsWith ("1 / 3")
                         && text_style::shownWidth (box->getLookAndFeel().getComboBoxFont (*box), shown) + 26.0f
                                <= static_cast<float> (box->getWidth()),
                     "300%: the CHECK SET name fits with its rank: " + shown);
        }
    }
}

inline void verifyReferenceCheckPage()
{
    using namespace reference_guide_contract;
    auto state = named ("ready");
    state.separateComparisons = true;
    state.comparisonSlot = 2;
    state.comparisonMode = "loudness_match";
    state.checks = { { "chk-low/cand-1", "Low End  /  Song 1" }, { "chk-low/cand-2", "Low End  /  Song 2" },
                     { "chk-vocal/cand-1", "Vocal  /  Song 1" }, { "chk-air/", "Air / NO SOURCE IN KIRIN OS" } };
    state.checkId = "chk-low/cand-1";
    state.aKirin = kirinWindow (0.0f, { -20.0, -14.0, -18.0, -30.0 }, 300);
    state.cueKirin = kirinWindow (-6.0f, { -16.5, -11.5, -15.0, -28.5 }, 300);
    state.aWindowLoudness = -12.0;
    state.cueLoudness = -9.0;  // 鳴らすときの gain は −3 dB
    state.cueStartSeconds = 62.0; state.cueEndSeconds = 92.0; state.sourceDurationSeconds = 295.0; state.cueLoops = true;

    require (std::abs (reference_ui::comparisonGainDb (state) + 3.0) < 1.0e-9
                 && reference_ui::matchReadout (state) == juce::String (juce::CharPointer_UTF8 ("ON PLAY: C \xe2\x88\x92" "3.0 dB")),
             "before C plays, the page says the gain C will play at");
    // 仕様 C：C は待たない。押す前に数えるものは無く、鳴らしてから状態の行が進み具合を言う。
    {
        auto waiting = state;
        waiting.aWindowLoudness = std::numeric_limits<double>::quiet_NaN(); waiting.aWindowBlocks = 120; waiting.aWindowNeededBlocks = 300;
        require (reference_ui::matchReadout (waiting).isEmpty(), "before C plays, nothing counts up");
        waiting.bSelected = waiting.audibleHeard = waiting.matchProvisional = true; waiting.audibleComparisonSlot = waiting.comparisonSlot = 2;
        waiting.tracking = reference_audition::TrackingState::fixed;
        const auto text = reference_ui::referenceStatusLine (waiting).text, line = text.fromFirstOccurrenceOf ("LOOP  /  ", false, false).upToFirstOccurrenceOf ("  /  ", false, false);
        require (text.contains ("1:02-1:32 LOOP  /  ") && line == "LEVEL MATCHING A 12 OF 30 s" && i18n::translate (line, i18n::Language::japanese) != line,
                 "while C plays and A fills the Cue's window, the status line names the looped section, then how far it has come");
    }
    // 2026-10-04：凡例は比べる側が曲のどの部分かを言う。B は時刻も添える。
    {
        using reference_audition::CuePart;
        const auto nan = std::numeric_limits<double>::quiet_NaN();
        require (reference_ui::cuePartLegend ("B", CuePart::chorus, 62.0, 84.0, true) == "B CHORUS 1:02-1:24"
                     && reference_ui::cuePartLegend ("B", CuePart::loudest, 45.0, 75.0, true) == "B LOUDEST 30 s 0:45-1:15"
                     && reference_ui::cuePartLegend ("B", CuePart::cue, 5.0, 15.0, true) == "B CUE 0:05-0:15"
                     && reference_ui::cuePartLegend ("B", CuePart::whole, 0.0, 259.0, true) == "B WHOLE"
                     && reference_ui::cuePartLegend ("C", CuePart::chorus, 62.0, 84.0, false) == "C CHORUS"
                     && reference_ui::cuePartLegend ("C", CuePart::unknown, nan, nan, false) == "C CUE",
                 "the legend names the part each side plays");
        const auto japanese = [] (const juce::String& english) { return i18n::translate (english, i18n::Language::japanese); };
        require (japanese ("B CHORUS 1:02-1:24") == juce::String (juce::CharPointer_UTF8 ("B\xe3\x82\xb5\xe3\x83\x93 1:02-1:24"))
                     && japanese ("B WHOLE") == juce::String (juce::CharPointer_UTF8 ("B\xe6\x9b\xb2\xe5\x85\xa8\xe4\xbd\x93"))
                     && japanese ("A LAST 18 s / C CHORUS")
                            == juce::String::fromUTF8 (u8"A直近18秒 ／ Cサビ")
                     && japanese ("B LOUDEST 30 s 0:45-1:15") != "B LOUDEST 30 s 0:45-1:15"
                     && japanese ("C LOUDEST 30 s") != "C LOUDEST 30 s" && japanese ("C WHOLE") != "C WHOLE",
                 "Japanese listening parts preserve source roles and time ranges");
        require (japanese (reference_ui::listeningGuide ('V')).contains (juce::String (juce::CharPointer_UTF8 ("\xe8\x80\xb3")))  // 耳
                     && japanese (reference_ui::listeningGuide ('C')).contains ("C")
                     && japanese ("TARGET RANGE") == juce::String::fromUTF8 (u8"目標の範囲"),
                 "the listening guide and the B set range read in Japanese");
        auto chorusCheck = state;
        chorusCheck.cuePart = CuePart::chorus;
        require (reference_ui::cueSpectrumLegend (chorusCheck).contains (" / C CHORUS"), "the C legend names the chorus");
    }
    reference_ui::Component panel;
    panel.setVisible (true);
    panel.setPresentationContext (presentation::forEditor (900, 600));
    panel.setSize (888, 470);
    panel.setState (state);
    auto* tabs = dynamic_cast<reference_ui::CheckTabs*> (panel.findChildWithID ("reference-check-tabs"));
    auto* choice = dynamic_cast<juce::ComboBox*> (panel.findChildWithID ("reference-check-choice"));
    auto* details = dynamic_cast<juce::Button*> (panel.findChildWithID ("reference-check-details"));
    auto* song = dynamic_cast<juce::ComboBox*> (panel.findChildWithID ("reference-check-song"));
    auto* match = dynamic_cast<juce::TextButton*> (panel.findChildWithID ("reference-match"));
    auto* version = panel.findChildWithID ("reference-version");
    auto* check = panel.findChildWithID ("reference-check");
    require (tabs && choice && details && song && match && version && check, "C owns its selector, details, song and MATCH");
    require (! tabs->isVisible() && choice->isVisible() && choice->getNumItems() == 3
                 && choice->getItemText (0) == "Low End" && choice->getItemText (2) == "Air"
                 && choice->getText() == "Low End" && song->isVisible() && song->getNumItems() == 2
                 && song->getText() == "Song 1" && match->isVisible() && ! version->isVisible() && ! check->isVisible(),
             "C shows one ordered Check selector and its song, not V or the old tabs");
    require (panel.getLocalBounds().contains (choice->getBounds()) && ! details->getToggleState(), "selector fits and details start closed");
    {
        auto separated = state;
        separated.checks = { { "chk-ab/cand-1", "A  /  B  /  Song 1", "A  /  B", "Song 1" },
                             { "chk-ab/cand-2", "A  /  B  /  Song 2", "A  /  B", "Song 2" } };
        separated.checkId = "chk-ab/cand-1";
        panel.setState (separated);
        require (choice->getNumItems() == 1 && choice->getItemText (0) == "A  /  B"
                     && song->getNumItems() == 2 && song->getText() == "Song 1",
                 "a CHECK name holding the separator keeps its name and songs");
        panel.setState (state);
    }
    juce::String chosen;
    int heard = 0, matched = 0, otherActions = 0;
    panel.onSelectCheck = [&] (const juce::String& id) { chosen = id; };
    panel.onSelectC = [&] { ++heard; };
    panel.onMatch = [&] { ++matched; };
    panel.onSelectA = [&] { ++otherActions; }; panel.onSetFollowA = [&] (bool) { ++otherActions; };
    panel.onSetCheckSong = [&] (bool) { ++otherActions; }; panel.onNudgeFollow = [&] (int, double) { ++otherActions; };
    choice->setSelectedId (2, juce::sendNotificationSync);
    require (chosen == "chk-vocal/cand-1", "selecting a Check keeps the song when available");
    song->setSelectedId (2, juce::sendNotificationSync);
    require (chosen == "chk-low/cand-2", "the song is chosen within the Check");
    chosen.clear();
    details->onClick(); details->onClick();
    require (! details->getToggleState() && chosen.isEmpty() && heard == 0 && matched == 0 && otherActions == 0
                 && panel.state().checkId == state.checkId && panel.state().followA == state.followA
                 && panel.state().song.chosen == state.song.chosen && panel.state().comparisonMode == state.comparisonMode,
             "opening and closing details changes neither selections nor audio and comparison actions");
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage scoped (language);
        reference_ui::Component compact;
        compact.setVisible (true); compact.setPresentationContext (presentation::forEditor (300, 200));
        compact.setSize (288, 136); compact.setState (state);
        auto* compactDetails = dynamic_cast<juce::Button*> (compact.findChildWithID ("reference-check-details"));
        require (compactDetails && compactDetails->isVisible(), "100% C offers details");
        compactDetails->onClick();
        for (const auto* id : { "reference-loop", "reference-follow-a", "reference-compare", "reference-match" })
        {
            auto* control = compact.findChildWithID (id);
            require (control && control->isVisible() && ! control->getBounds().isEmpty()
                         && compact.getLocalBounds().contains (control->getBounds()),
                     juce::String ("100% C keeps its controls reachable: ") + id);
        }
        auto* compare = compact.findChildWithID ("reference-compare");
        auto* cue = compare->findChildWithID ("reference-compare-cue");
        auto* whole = compare->findChildWithID ("reference-compare-song");
        require (cue && whole && cue->isVisible() && whole->isVisible(), "100% details shows both CUE and SONG");
        compactDetails->onClick();
        auto original = state; original.comparisonMode = "original"; compact.setState (original);
        auto* unavailableMatch = compact.findChildWithID ("reference-match");
        require (unavailableMatch->isVisible() && ! unavailableMatch->isEnabled()
                     && unavailable::reasonAt (unavailableMatch).isNotEmpty(),
                 "an unavailable MATCH remains visible and explains why");
    }
    match->onClick();
    require (heard == 1 && matched == 0, "MATCH while C is silent plays C matched");

    // 書き出し（見た目の確認用）：KIRIN_REFERENCE_UI_ABCV_OUTPUT=<dir>。
    const auto write = [] (juce::Component& target, const juce::String& name)
    {
        const auto directory = juce::SystemStats::getEnvironmentVariable ("KIRIN_REFERENCE_UI_ABCV_OUTPUT", {});
        if (directory.isEmpty()) return;
        juce::Image image (juce::Image::ARGB, target.getWidth(), target.getHeight(), true);
        juce::Graphics graphics (image);
        graphics.fillAll (juce::Colour (0xff16110d));
        target.paintEntireComponent (graphics, true);
        juce::FileOutputStream stream { juce::File (directory).getChildFile (name) };
        if (stream.openedOk()) { stream.setPosition (0); stream.truncate(); juce::PNGImageFormat().writeImageToStream (image, stream); }
    };
    write (panel, "abcv_c_900.png");

    state.bSelected = state.audibleHeard = true;
    state.audibleComparisonSlot = 2;
    state.appliedGainDb = -2.5;
    state.cuePlayheadSeconds = 70.0;
    panel.setState (state);
    // 鳴っていれば gain だけ（合わせて固定したことは状態の行が言い、色で鳴っていると分かる。2026-10-05。
    // 「MATCH済み / C −1.2…」と切れていた）。
    require (reference_ui::matchReadout (state) == juce::String (juce::CharPointer_UTF8 ("C \xe2\x88\x92" "2.5 dB")),
             "while C plays, the page reads the gain it plays at (the status line says it is matched and fixed)");
    match->onClick();
    require (matched == 1 && heard == 1, "MATCH while C plays matches it again");
    write (panel, "abcv_c_900_playing.png");
    state.viewBindings = { "spectrum_full" };
    panel.setState (state);
    details->onClick();  // inspect the additional views and timeline
    write (panel, "abcv_c_900_spectrum.png");
    // 2026-10-04（下の行の説明）：指した項目の説明。部品は今の説明（ツールチップ）、図は描いたときに添えた説明。
    namespace text = reference_ui::help_text;
    std::set<juce::String> helpSeen;
    {
        const auto texts = helpTextsOf (panel);
        for (const auto* expected : { text::cueSpectrum, text::blauert, text::cueBands, text::cueBar })
            require (texts.count (expected) == 1, juce::String ("pointing at the C page explains it: ") + expected);
        require (texts.count (match->getTooltip()) == 1 && reference_ui::help::shownInLine (*match),
                 "a control's own help goes to the line too, not to a popup");
        for (const auto* id : { "reference-a", "reference-b", "reference-c", "reference-ref" })
            if (auto* button = dynamic_cast<juce::Button*> (panel.findChildWithID (id)); button != nullptr && button->isVisible())
                require (panel.helpAt (button->getBounds().getCentre()) == button->getTooltip(),
                         juce::String ("pointing at a role button puts its help in the line: ") + id + " -> \""
                             + panel.helpAt (button->getBounds().getCentre()) + "\" vs \"" + button->getTooltip() + "\"");
        helpSeen.insert (texts.begin(), texts.end());
    }
    // 2026-10-04（範囲の帯）：Dynamics・Loudness・Stereo・Waveform・Transient は A と C の帯。A がたまる前は C だけ。
    {
        auto strips = state;
        auto measurement = std::make_shared<reference_audition::RuntimeDetailedMeasurement>();
        measurement->audio = { 48'000, 2, 295 * 48'000 };
        const std::int64_t hop = 9'600;  // 200 ms（Kirin OS の長い曲の区間）
        const auto hops = 295 * 48'000 / hop;
        reference_audition::RuntimeNullableIntegerSeries crest, lufsM, lufsS, correlation, width;
        reference_audition::RuntimeMeasurementWaveform waveform { hop, { {}, {} }, { {}, {} } };
        reference_audition::RuntimeMeasurementTransient transient { hop, {} };
        for (std::int64_t index = 0; index < hops; ++index)
        {
            const auto wave = std::sin (static_cast<double> (index) * 0.37);
            crest.push_back (std::llround ((12.0 + 1.5 * wave) * 1000.0));
            lufsM.push_back (std::llround ((-9.0 + 3.0 * wave) * 1000.0));
            lufsS.push_back (std::llround ((-9.5 + 2.0 * wave) * 1000.0));
            correlation.push_back (std::llround ((0.6 + 0.1 * wave) * 1000.0));
            width.push_back (std::llround ((50.0 + 8.0 * wave) * 100.0));
            for (int c = 0; c < 2; ++c)
            {
                waveform.samplePeakMillidbfs[static_cast<size_t> (c)].push_back (std::llround ((-1.0 + 0.8 * wave) * 1000.0));
                waveform.rmsMillidbfs[static_cast<size_t> (c)].push_back (std::llround ((-13.0 + 1.5 * wave) * 1000.0));
            }
            transient.onsetStrengthQ15.push_back (std::llround (std::max (0.0, wave) * 0.2 * 32'767.0));
        }
        measurement->dynamics = reference_audition::RuntimeMeasurementTimeline { hop, { { "crest_millidb", crest } } };
        measurement->loudness = reference_audition::RuntimeMeasurementTimeline { hop, { { "lufs_m_millilu", lufsM }, { "lufs_s_millilu", lufsS } } };
        measurement->stereo = reference_audition::RuntimeMeasurementTimeline { hop, { { "correlation_milli", correlation }, { "width_basis_points", width } } };
        measurement->waveform = waveform;
        measurement->transient = transient;
        strips.cueMeasurement = measurement;
        strips.cuePart = reference_audition::CuePart::chorus;
        auto timeline = std::make_shared<reference_audition::VisualTimeline>();
        timeline->binding.matchWindowBlocks = 300;
        timeline->aTickChannels = 2;
        auto ticks = std::make_shared<std::vector<KirinReferenceVisualBin>>();
        for (int index = 0; index < 300; ++index)
        {
            const auto wave = std::sin (static_cast<double> (index) * 0.21);
            KirinReferenceVisualBin bin {};
            bin.frames = 4'800;
            const auto mid = 48.0 * (1.0 + 0.3 * wave), side = mid * 0.16;
            bin.mid = mid; bin.side = side; bin.cross = mid - side;
            bin.rms[0] = bin.rms[1] = std::sqrt ((mid + side) / 4'800.0);
            bin.peak[0] = bin.peak[1] = bin.rms[0] * 3.2;
            bin.true_peak = bin.rms[0] * 3.4;
            bin.momentary_lufs = -11.0 + 2.0 * wave;
            bin.short_lufs = -11.5 + 1.0 * wave;
            ticks->push_back (bin);
        }
        timeline->aTicks = ticks;
        strips.visualTimeline = timeline;
        strips.aKirin = state.aKirin;
        const auto differentPixels = [] (const juce::Image& left, const juce::Image& right)
        {
            int count = 0;
            for (int y = 0; y < std::min (left.getHeight(), right.getHeight()); ++y)
                for (int x = 0; x < std::min (left.getWidth(), right.getWidth()); ++x)
                    if (left.getPixelAt (x, y) != right.getPixelAt (x, y)) ++count;
            return count;
        };
        juce::Image previous;
        for (const auto* binding : { "dynamics", "loudness", "stereo", "waveform", "transient" })
        {
            strips.viewBindings = { binding };
            panel.setState (strips);
            write (panel, juce::String ("abcv_c_900_") + binding + ".png");
            const auto image = panel.createComponentSnapshot (panel.getLocalBounds());
            require (previous.isNull() || differentPixels (previous, image) > 500, "each Check draws its own strips");
            previous = image;
        }
        verifyCrestMarkerUi (panel, strips, measurement, differentPixels);
        strips.viewBindings = { "dynamics", "loudness" };  // Kirin OS の Dynamics の Check は 2 つの図を並べる（狭い枠）
        panel.setState (strips);
        write (panel, "abcv_c_900_dynamics_loudness.png");
        auto waiting = strips;
        waiting.viewBindings = { "dynamics" };
        waiting.visualTimeline = std::make_shared<reference_audition::VisualTimeline>();
        panel.setState (waiting);
        write (panel, "abcv_c_900_dynamics_waiting.png");
        const auto waitingImage = panel.createComponentSnapshot (panel.getLocalBounds());
        strips.viewBindings = { "dynamics" };
        panel.setState (strips);
        require (differentPixels (waitingImage, panel.createComponentSnapshot (panel.getLocalBounds())) > 200,
                 "until A has 3 seconds, only C's strips are drawn");
        for (const auto* binding : { "dynamics", "loudness", "stereo", "waveform", "transient" })
        {
            strips.viewBindings = { binding };
            panel.setState (strips);
            const auto texts = helpTextsOf (panel);
            require (texts.count (text::strips) == 1 && texts.size() >= 6, juce::String ("pointing at the strips explains them: ") + binding);
            helpSeen.insert (texts.begin(), texts.end());
        }
        for (const auto* expected : { text::crest, text::movement, text::momentary, text::width, text::correlation, text::peak,
                                      text::rms, text::onset, text::attack })
            require (helpSeen.count (expected) == 1, juce::String ("every strip explains itself: ") + expected);
    }
    state.viewBindings.clear();

    state.comparisonMode = "original";
    panel.setState (state);
    require (match->isVisible() && unavailable::reasonAt (match).isNotEmpty() && reference_ui::matchReadout (state) == "ORIGINAL LEVEL"
                 && std::abs (reference_ui::comparisonGainDb (state)) < 1.0e-12,
             "a Check at its original level explains why MATCH is unavailable and compares as heard");

    state.comparisonMode = "loudness_match";
    state.bSelected = state.audibleHeard = false;
    panel.setPresentationContext (presentation::forEditor (600, 400));
    panel.setSize (588, 300);
    panel.setState (state);
    // 200% C uses the compact C picker, not the pre-1.1.60 Version selector.
    require (! tabs->isVisible() && match->isVisible() && ! version->isVisible(),
             "200% C shows MATCH and does not expose the V selector");
    require (helpTextsOf (panel).empty() && ! reference_ui::help::shownInLine (*match),
             "below 300% the help stays in the popups it had");
    panel.onSelectCheck = {}; panel.onSelectC = {}; panel.onMatch = {};

    // V は主の比較と、音や C の選択を変えずに開く詳細を持つ。
    auto vState = state;
    vState.comparisonSlot = 1;
    vState.bSelected = vState.audibleHeard = true;
    vState.audibleComparisonSlot = 1;
    vState.appliedGainDb = -0.9;
    vState.versions = { { "v1", "Mix v7" }, { "v2", "Mix v6" } };
    vState.versionId = "v1";
    auto timeline = std::make_shared<reference_audition::VisualTimeline>();
    timeline->aPairKirin = kirinWindow (0.0f, { -20.0, -14.0, -18.0, -30.0 }, 300);
    timeline->vPairKirin = kirinWindow (3.0f, { -19.5, -13.0, -17.5, -29.0 }, 300);
    vState.visualTimeline = timeline;
    reference_ui::Component vPanel;
    vPanel.setVisible (true);
    vPanel.setPresentationContext (presentation::forEditor (900, 600));
    vPanel.setSize (888, 470);
    vPanel.setState (vState);
    auto* vTabs = dynamic_cast<reference_ui::CheckTabs*> (vPanel.findChildWithID ("reference-check-tabs"));
    auto* lanes = dynamic_cast<reference_ui::ComparisonView*> (vPanel.findChildWithID ("reference-comparison-view"));
    auto* vChoice = dynamic_cast<juce::ComboBox*> (vPanel.findChildWithID ("reference-check-choice"));
    auto* vDetails = dynamic_cast<juce::Button*> (vPanel.findChildWithID ("reference-check-details"));
    require (vTabs && lanes && vChoice && vDetails && ! vTabs->isVisible() && ! vChoice->isVisible()
                 && vDetails->isVisible() && ! vDetails->getToggleState() && lanes->sameSectionCheck() == "TONE"
                 && vPanel.findChildWithID ("reference-version")->isVisible() && ! vPanel.findChildWithID ("reference-preset")->isVisible()
                 && ! vPanel.findChildWithID ("reference-cue")->isVisible() && ! vPanel.findChildWithID ("reference-check-song")->isVisible(),
             "V begins with its main comparison and closed details");
    vDetails->onClick();
    require (vChoice->isVisible() && vChoice->getNumItems() == 9, "V details expose the comparison views");
    {
        auto* versionField = vPanel.findChildWithID ("reference-version");
        auto* cButton = vPanel.findChildWithID ("reference-c");
        require (versionField != nullptr && cButton != nullptr && versionField->getWidth() > 400,
                 "without the CHECK SET, VERSION takes the whole selector row (the AUTO mark is not cut)");
        auto noChecks = vState;
        noChecks.checks.clear();
        vPanel.setState (noChecks);
        require (vChoice->isVisible() && vChoice->getNumItems() == 9, "V views do not depend on C Checks");
        vPanel.setState (vState);
    }
    juce::String vChosen;
    vPanel.onSelectCheck = [&] (const juce::String& id) { vChosen = id; };
    vChoice->setSelectedId (5, juce::sendNotificationSync);
    require (lanes->sameSectionCheck() == "LOW END" && vChosen.isEmpty() && reference_ui::sameSectionReady (timeline.get()),
             "a V tab compares the same section without changing the sound or C's choice");
    write (vPanel, "abcv_v_900_check.png");
    // 2026-10-04（範囲の帯）：Dynamics・Stereo などの Check は、同じ区間の A と V の時間の線と帯。
    {
        auto pairs = std::make_shared<reference_audition::VisualTimeline> (*timeline);
        auto a = std::make_shared<std::vector<KirinReferenceVisualBin>>(), v = std::make_shared<std::vector<KirinReferenceVisualBin>>();
        for (int index = 0; index < 240; ++index)
        {
            for (auto [ticks, level, spread] : { std::tuple { a.get(), 1.0, 0.16 }, std::tuple { v.get(), 0.8, 0.25 } })
            {
                const auto wave = std::sin (static_cast<double> (index) * 0.17 + (level < 1.0 ? 0.6 : 0.0));
                KirinReferenceVisualBin bin {};
                bin.frames = 4'800;
                const auto mid = 48.0 * level * (1.0 + 0.4 * wave), side = mid * spread;
                bin.mid = mid; bin.side = side; bin.cross = mid - side;
                bin.rms[0] = bin.rms[1] = std::sqrt ((mid + side) / 4'800.0);
                bin.peak[0] = bin.peak[1] = bin.rms[0] * (3.0 + 0.4 * wave);
                bin.true_peak = bin.peak[0] * 1.05;
                bin.momentary_lufs = -11.0 + 20.0 * std::log10 (level) + 2.5 * wave;
                bin.short_lufs = -11.5 + 20.0 * std::log10 (level) + 1.2 * wave;
                ticks->push_back (bin);
            }
        }
        pairs->aPairTicks = a;
        pairs->vPairTicks = v;
        pairs->pairTickChannels = 2;
        auto stripsState = vState;
        stripsState.visualTimeline = pairs;
        stripsState.checkViewBindings.clear();  // V の項目の表示は決まっていて、C の Check の表示を見ない
        vPanel.setState (stripsState);
        vChoice->setSelectedId (3, juce::sendNotificationSync);
        write (vPanel, "abcv_v_900_dynamics.png");
        {
            const auto texts = helpTextsOf (vPanel);
            for (const auto* expected : { text::crest, text::movement, text::attack, text::onset })
                require (texts.count (expected) == 1, juce::String ("V's DYNAMICS shows crest, movement, attack and onset: ") + expected);
            helpSeen.insert (texts.begin(), texts.end());
        }
        const auto dynamicsImage = vPanel.createComponentSnapshot (vPanel.getLocalBounds());
        vChoice->setSelectedId (4, juce::sendNotificationSync);
        write (vPanel, "abcv_v_900_stereo.png");
        {
            const auto texts = helpTextsOf (vPanel);
            for (const auto* expected : { text::width, text::correlation, text::timeLines, text::versionBands, text::versionTabs })
                require (texts.count (expected) == 1, juce::String ("pointing at the V page explains it: ") + expected);
            helpSeen.insert (texts.begin(), texts.end());
        }
        int changed = 0;
        const auto stereoImage = vPanel.createComponentSnapshot (vPanel.getLocalBounds());
        for (int y = 0; y < stereoImage.getHeight(); ++y)
            for (int x = 0; x < stereoImage.getWidth(); ++x)
                if (stereoImage.getPixelAt (x, y) != dynamicsImage.getPixelAt (x, y)) ++changed;
        require (changed > 500, "V's DYNAMICS and STEREO draw their own strips");
        vPanel.setState (vState);
    }
    vChoice->setSelectedId (1, juce::sendNotificationSync);
    require (lanes->sameSectionCheck().isEmpty(), "WHOLE returns to the song timeline");
    {
        const auto texts = helpTextsOf (vPanel);
        require (texts.count (text::whole) == 1 && texts.count (text::versionTabs) == 1, "pointing at WHOLE explains it");
        helpSeen.insert (texts.begin(), texts.end());
    }
    verifyReferenceHelpFits (helpSeen);
    vPanel.onSelectCheck = {};

    // CHECK SET：Kirin OS で順位を付けたセットだけを順位の順に「1 / 2」を添えて出し、選んでいる Preset は残す。
    reference_ui::State sets;
    sets.presets = { { "basic", "Basic 5" }, { "master", "Mastering" }, { "old", "Old" }, { "other", "Other" } };
    sets.presetId = "old";
    reference_ui::runtime_view::rankCheckSets (sets, {});
    require (sets.presets.size() == 4, "without ranks every Preset stays (older Kirin OS)");
    reference_ui::runtime_view::rankCheckSets (sets, { { "master", "r1", 1 }, { "basic", "r2", 2 } });
    require (sets.presets.size() == 3 && sets.presets[0].label == "Mastering   1 / 2" && sets.presets[1].label == "Basic 5   2 / 2"
                 && sets.presets[2].id == "old",
             "CHECK SET lists the ranked sets in rank order, and keeps the chosen one");
    verifyFactoryCheckSetsFit();
}
}
