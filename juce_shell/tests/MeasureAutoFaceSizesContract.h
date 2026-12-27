#pragma once
#include "../src/HyphaLanguage.h"
#include "../src/HyphaObservatoryButton.h"
#include "../src/HyphaObservatoryView.h"
#include "../src/HyphaTextStyle.h"
#include <cstdlib>
#include <iostream>
#include <memory>
#include <set>
#include <vector>

// The AUTO face at 900x600 and 1420x1010, every state in both languages, judged on
// the glyphs JUCE really draws: the smallest font, no cut word, no ink on ink.
namespace hypha::tests
{
namespace auto_face_sizes
{
constexpr float smallestPx = 14.0f;

class Probe final : public juce::LowLevelGraphicsSoftwareRenderer
{
public:
    struct Run { float baseline {}; juce::Rectangle<float> ink; };
    explicit Probe (const juce::Image& image) : juce::LowLevelGraphicsSoftwareRenderer (image) {}
    void setOrigin (juce::Point<int> p) override
    {
        at = juce::AffineTransform::translation (float (p.x), float (p.y)).followedBy (at);
        juce::LowLevelGraphicsSoftwareRenderer::setOrigin (p);
    }
    void addTransform (const juce::AffineTransform& t) override
    {
        at = t.followedBy (at);
        juce::LowLevelGraphicsSoftwareRenderer::addTransform (t);
    }
    void saveState() override { kept.push_back (at); juce::LowLevelGraphicsSoftwareRenderer::saveState(); }
    void restoreState() override
    {
        if (! kept.empty()) { at = kept.back(); kept.pop_back(); }
        juce::LowLevelGraphicsSoftwareRenderer::restoreState();
    }
    void drawGlyph (int glyph, const juce::AffineTransform& t) override
    {
        const auto font = getFont();
        juce::Path outline;
        if (auto face = font.getTypefacePtr()) face->getOutlineForGlyph (glyph, outline);
        if (! outline.isEmpty())
        {
            const auto placed = juce::AffineTransform::scale (font.getHeight() * font.getHorizontalScale(), font.getHeight())
                                    .followedBy (t);
            const auto local = outline.getBoundsTransformed (placed);
            const auto clip = getClipBounds().toFloat().expanded (0.75f);
            if (local.getX() < clip.getX() || local.getRight() > clip.getRight()
                || local.getY() < clip.getY() || local.getBottom() > clip.getBottom()) ++clipped;
            heights.insert (juce::roundToInt (font.getHeight() * 10.0f));
            const auto ink = local.transformedBy (at);
            const auto baseline = juce::Point<float>().transformedBy (t.followedBy (at)).y;
            if (runs.empty() || std::abs (runs.back().baseline - baseline) > 0.5f
                || ink.getX() > runs.back().ink.getRight() + font.getHeight() * 1.5f
                || ink.getRight() < runs.back().ink.getX())
                runs.push_back ({ baseline, ink });
            else
                runs.back().ink = runs.back().ink.getUnion (ink);
        }
        juce::LowLevelGraphicsSoftwareRenderer::drawGlyph (glyph, t);
    }
    int collisions() const
    {
        int count = 0;
        for (std::size_t i = 0; i < runs.size(); ++i)
            for (std::size_t j = i + 1; j < runs.size(); ++j)
                if (runs[i].ink.reduced (0.5f).intersects (runs[j].ink.reduced (0.5f))) ++count;
        return count;
    }
    std::vector<Run> runs;
    std::set<int> heights;
    int clipped = 0;
private:
    juce::AffineTransform at;
    std::vector<juce::AffineTransform> kept;
};

inline measure_face::AutoSnapshot filled (measure_face::SessionStage stage)
{
    using namespace measure_face;
    AutoSnapshot a; a.run = 81; a.revision = 4; a.stage = stage; a.autoObservedRun = 81;
    a.measured = 210; a.decided = 389;
    // A measured LEVEL x FREQ surface, so the map and its axis words are drawn too.
    for (int j = 0; j <= 20; ++j)
        for (int i = 0; i <= 30; ++i)
        {
            ObservedPoint p;
            auto& step = p.selection;
            step.origin = { 81, std::uint64_t (1 + i + j * 31) };
            step.plan = step.origin.ordinal; step.sampleRate = 48000; step.buffer = 512;
            step.repeats = 3; step.family = "LEVEL x FREQ";
            const auto hz = juce::jmin (20000., 20. * std::exp2 (i / 3.));
            step.segments = { { Wave::silence, 0., 0., -60., 4800, 0, "L/R" },
                              { Wave::sine, hz, hz, -60. + 3. * j, 24000, 1, "L/R" },
                              { Wave::silence, 0., 0., -60., 14400, 0, "L/R" } };
            step.focus = 1;
            p.measured = p.coherent = i != 7;
            p.delta = std::exp (-0.04 * (i - 17) * (i - 17)) * (0.5 + j * 0.11);
            a.points.push_back (std::move (p));
        }
    for (int i = 0; i < 6; ++i)
        a.rows.push_back ({ MeasureLayout::inventoryTitle (i), {}, {}, {}, {} });
    a.rows[0].reading = "0.02 ms"; a.rows[1].reading = "-12.40 dB"; a.rows[2].reading = "-2.40 dB";
    a.rows[3].reading = "-57.80 dB"; a.rows[4].reading = "0.10 dB"; a.rows[5].reading = "-0.80 LU";
    for (int i = 0; i < 6; ++i) // each reading stands on an observed point, as the product's rows do
        a.rows[std::size_t (i)].origin = a.points[std::size_t (17 - i + (16 - i) * 31)].selection.origin;
    return a;
}
}

inline bool verifyAutoFaceSizes()
{
    using namespace measure_face;
    using auto_face_sizes::filled;
    constexpr int sizes[][2] { {900,600}, {1200,800}, {1420,1010} };
    const bool report = std::getenv ("KIRIN_AUTOFACE_SIZES") != nullptr;
    const auto pictures = juce::SystemStats::getEnvironmentVariable ("KIRIN_AUTOFACE_PICTURES", {});
    bool ok = true;
    struct State { juce::String name; AutoSnapshot shot; std::uint64_t saved {}; std::uint8_t plan {}; };
    std::vector<State> states;
    AutoSnapshot idle; idle.status = juce::String::fromUTF8 (u8"PRESS 1 · −60 dBFS");
    states.push_back ({ "idle-quick", idle });
    states.push_back ({ "idle-full", idle, 0, 1 });
    AutoSnapshot pressed; pressed.run = 81; pressed.revision = 2; pressed.stage = SessionStage::measuring;
    pressed.status = juce::String::fromUTF8 (u8"POST MUTE 3 · −40 dBFS");
    states.push_back ({ "pressed", pressed });
    auto measuring = filled (SessionStage::measuring);
    measuring.status = juce::String::fromUTF8 (u8"POST MUTE 7 · 0 dBFS");
    states.push_back ({ "measuring", measuring });
    auto quickRunning = measuring; quickRunning.measured = 13; quickRunning.decided = 34;
    states.push_back ({ "quick-running", quickRunning });
    auto fullRunning = measuring; fullRunning.measured = 57; fullRunning.decided = 184;
    states.push_back ({ "full-running", fullRunning, 0, 1 });
    auto quickDone = filled (SessionStage::complete); quickDone.measured = quickDone.decided = 34; quickDone.fileToken = 71;
    states.push_back ({ "quick-done", quickDone });
    auto timed = measuring; timed.plannedLeftMs = 230000.0;
    states.push_back ({ "time-left", timed });
    auto partial = filled (SessionStage::stopped);
    partial.status = "STOP"; partial.interruptedRun = 81; partial.fileToken = 71;
    states.push_back ({ "stopped", partial });
    auto resumable = partial; resumable.resumable = true;
    states.push_back ({ "resumable", resumable, 0, 1 });
    auto continuing = resumable; continuing.continuing = true;
    states.push_back ({ "continuing", continuing, 0, 1 });
    auto cut = continuing; // a run cut after five items, as REAPER showed it
    cut.measured = 5; cut.decided = 34; cut.status = juce::String::fromUTF8 (u8"PRESS 1 · −60 dBFS");
    for (auto& point : cut.points) point.measured = point.coherent = false;
    cut.rows[0].reading = "0.00 samples"; cut.rows[0].state = "UNCALIBRATED";
    cut.rows[1].reading = "0.00 dB"; cut.rows[3].reading = "-171.47 dB";
    for (const int i : { 0, 1, 3 }) // the three readings stand on points that were measured
        for (auto& point : cut.points)
            if (point.selection.origin.ordinal == cut.rows[std::size_t (i)].origin.ordinal)
            {
                point.measured = point.coherent = true;
                point.delta = 0.0;
            }
    for (const int i : { 2, 4, 5 }) { cut.rows[std::size_t (i)].reading.clear(); cut.rows[std::size_t (i)].origin = {}; }
    states.push_back ({ "cut", cut, 0, 1 });
    auto over = cut; over.continuing = false; // the same list after Start over was pressed
    states.push_back ({ "cut-pressed", over, 0, 1 });
    auto gaps = filled (SessionStage::complete);
    gaps.measured = 381; gaps.status = "PARTIAL 8 CPU STATE UNKNOWN COUNT"; gaps.unfound = 5; gaps.fileToken = 71;
    states.push_back ({ "gaps", gaps });
    auto finished = filled (SessionStage::complete);
    finished.measured = 389; finished.fileToken = 71;
    states.push_back ({ "finished", finished });
    states.push_back ({ "saved", finished, 71 });
    for (const bool reference : { false, true })
    {
        auto fit = finished;
        fit.compressorEstimate = std::array<double, 2> { 4.0, -18.0 };
        fit.compressorEstimateReference = reference;
        states.push_back ({ reference ? "fit-reference" : "fit", fit });
    }
    for (const auto* word : { "NEARLY SETTLED", "STILL MOVING", "TAIL UNREAD", "VARYING", "UNSETTLED",
                              "NOT MEASURED", "BELOW FLOOR", "OUT OF RANGE", "NO QUIET REFERENCE",
                              "NO RESOLVED TRANSITION", "NO STABLE BURST", "NO STABLE STEP",
                              "FINAL NEAR ZERO", "LOW COHERENCE", "NOT ONE DELAY", "GAIN UNCHANGED" })
    {
        auto one = finished;
        one.rows[2].state = word;
        const juce::String word_ (word);
        if (word_ == "STILL MOVING") one.rows[2].reading = "-2.400 dB";
        else if (word_ == "UNSETTLED") one.rows[2].reading = "-31.20 ... -28.40 dBFS RMS";
        else if (word_ != "NEARLY SETTLED" && word_ != "VARYING")
        {
            one.rows[2].reading.clear();
            one.rows[2].origin = {};
        }
        states.push_back ({ juce::String ("state ") + word, one });
    }

    for (const auto lang : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage current (lang);
        for (const auto& size : sizes)
            for (const auto& state : states)
            {
                const auto view = std::make_unique<observatory::View> (observatory::Role::post);
                // 実機と同じ：画面に出ている窓と、読み口のある panel でだけ「始める」は押せる。
                view->addToDesktop (juce::ComponentPeer::windowIsTemporary);
                view->setVisible (true);
                view->setSize (size[0], size[1]);
                view->setDomain (observatory::Domain::measure);
                view->restoreMeasureMode (0);
                view->readProductSnapshots = [] (auto&, auto&) { return false; };
                view->setMeasurePath (true, false, true);
                view->syncProductPanel (true); // 画面に出ている印。これが無いと「始める」は熟さない
                view->onSignalRequest = [] (bool, auto, auto) {};
                view->onMeasureRequest = [] (const auto&) { return false; };
                view->onMeasureSaveFile = [] (auto) {};
                view->restoreAutoPlanMinutes (6, 30);
                view->restoreAutoPlan (state.plan);
                view->setSignalControls (71, true);
                view->setAutoSnapshot (state.shot);
                view->setMeasureFilePresentation (state.shot.fileToken);
                view->setSavedAutoFilePresentation (state.saved);
                // Start lights only after it has been offered for a second: pictures wait as a person would.
                for (int i = 0; pictures.isNotEmpty() && i < 13; ++i) { juce::Thread::sleep (100); view->setSignalControls (71, true); }

                const juce::Image image (juce::Image::ARGB, size[0], size[1], true, juce::SoftwareImageType());
                auto_face_sizes::Probe probe (image);
                juce::StringArray texts;
                {
                    juce::Graphics g (probe);
                    text_style::ShownTextLog log;
                    view->paintEntireComponent (g, false);
                    texts = log.texts();
                }
                const auto fail = [&] (const juce::String& what) {
                    std::cerr << "AUTO size " << what << " : " << state.name << " at " << size[0] << " "
                              << (lang == i18n::Language::english ? "en" : "ja") << " : "
                              << texts.joinIntoString (" | ") << '\n';
                    ok = false;
                };
                const float smallest = probe.heights.empty() ? 0.0f : float (*probe.heights.begin()) / 10.0f;
                if (smallest < auto_face_sizes::smallestPx) fail ("small font " + juce::String (smallest));
                const auto marker = juce::String::charToString (0x2026);
                for (const auto& text : texts)
                    if (text.endsWith (marker)) { fail ("cut word " + text); break; }
                if (state.name == "gaps" && ! texts.joinIntoString (" ").contains (i18n::tr ("PRE to POST time: not enough readings")))
                    fail ("CPU reason lost");
                if (probe.clipped > 0) fail ("clipped glyphs " + juce::String (probe.clipped));
                if (probe.collisions() > 0) fail ("ink on ink " + juce::String (probe.collisions()));
                if (auto* cards = view->findChildWithID ("measure-auto-inventory");
                    cards == nullptr || (cards->isVisible() && cards->getBounds() != view->autoContentBounds()))
                    fail ("the places that open a card are not where the cards are painted");
                auto* run = dynamic_cast<observatory::Button*> (view->findChildWithID ("measure-auto-run"));
                auto* save = dynamic_cast<observatory::Button*> (view->findChildWithID ("measure-save-result"));
                const bool unsaved = state.shot.fileToken != 0 && state.saved != state.shot.fileToken;
                const bool saveAsked = save != nullptr && save->isVisible() && save->isPrimary();
                if (run == nullptr || saveAsked != unsaved || run->isPrimary() == unsaved)
                    fail ("wrong primary action");
                auto* resume = dynamic_cast<observatory::Button*> (view->findChildWithID ("measure-auto-plan-resume"));
                if (state.shot.continuing && (resume == nullptr || ! resume->isVisible() || ! resume->getToggleState()
                                              || resume->getButtonText() != i18n::tr ("Carry on")))
                    fail ("a list that will continue does not say so");
                if (state.name == "cut-pressed" && (run == nullptr || ! run->isColourSpecified (juce::TextButton::textColourOffId)))
                    fail ("start over does not show on the main button");
                if (report)
                {
                    std::cout << "SIZES " << size[0] << " " << (lang == i18n::Language::english ? "en" : "ja")
                              << " " << state.name << " :";
                    for (const auto h : probe.heights) std::cout << " " << h / 10.0;
                    std::cout << " | save-primary " << int (saveAsked) << '\n';
                }
                // The last minute, once with a fresh list and once after 46 s without a finished item.
                if (pictures.isNotEmpty() && state.name == "time-left" && lang == i18n::Language::japanese && size[0] == 900)
                {
                    auto late = state.shot; late.plannedLeftMs = 80000.0; late.revision = 5;
                    view->setAutoSnapshot (late);
                    view->resized();
                    const auto shoot = [&] (const char* name) {
                        const juce::File file = juce::File (pictures).getChildFile (juce::String (name) + "-ja-900.png");
                        file.getParentDirectory().createDirectory();
                        file.deleteFile();
                        juce::FileOutputStream stream (file);
                        if (stream.openedOk())
                            juce::PNGImageFormat().writeImageToStream (
                                view->createComponentSnapshot (view->getLocalBounds(), true, 2.0f), stream);
                    };
                    shoot ("last-minute-fresh");
                    juce::Thread::sleep (46000);
                    late.revision = 6;
                    view->setAutoSnapshot (late);
                    shoot ("last-minute");
                }
                if (pictures.isNotEmpty())
                {
                    const juce::File file = juce::File (pictures).getChildFile (state.name.replaceCharacter (' ', '_')
                        + (lang == i18n::Language::english ? "-en-" : "-ja-") + juce::String (size[0]) + ".png");
                    file.getParentDirectory().createDirectory();
                    file.deleteFile();
                    juce::FileOutputStream stream (file);
                    if (stream.openedOk())
                        juce::PNGImageFormat().writeImageToStream (
                            view->createComponentSnapshot (view->getLocalBounds(), true, 2.0f), stream);
                }
            }
    }
    // 見せる絵だけ：小さい 2 つの大きさの AUTO と、PRE が無い時の SOUND の始め方。
    for (const auto& size : { std::array<int, 2> { 300, 200 }, std::array<int, 2> { 600, 400 }, std::array<int, 2> { 900, 600 } })
        for (const auto* shot : { "small-idle", "small-done", "sound-no-pre" })
        {
            if (pictures.isEmpty()) break;
            const i18n::ScopedLanguage current (i18n::Language::japanese);
            const auto view = std::make_unique<observatory::View> (observatory::Role::post);
            view->setVisible (true);
            view->setSize (size[0], size[1]);
            view->setDomain (observatory::Domain::measure);
            const bool sound = juce::String (shot) == "sound-no-pre";
            view->restoreMeasureMode (sound ? 1u : 0u);
            view->setMeasurePath (true, false, ! sound);
            view->onSignalRequest = [] (bool, auto, auto) {};
            view->onMeasureRequest = [] (const auto&) { return false; };
            view->restoreAutoPlanMinutes (6, 30);
            view->restoreAutoPlan (0);
            view->setSignalControls (71, true);
            if (sound) view->setMeasureSound ({}, "POST can measure alone. To compare, choose PRE above; if none is listed, add PRE before POST.", {});
            else view->setAutoSnapshot (juce::String (shot) == "small-idle" ? states.front().shot
                : std::find_if (states.begin(), states.end(), [] (const State& st) { return st.name == "finished"; })->shot);
            view->resized();
            const juce::File file = juce::File (pictures).getChildFile (juce::String (shot) + "-ja-" + juce::String (size[0]) + ".png");
            file.getParentDirectory().createDirectory();
            file.deleteFile();
            juce::FileOutputStream stream (file);
            if (stream.openedOk())
                juce::PNGImageFormat().writeImageToStream (view->createComponentSnapshot (view->getLocalBounds(), true, 2.0f), stream);
        }
    // 測り終えた画面でも、PRE があり DAW が止まっていれば、次の測定の釦は 1 秒で押せる（実機と同じ）。
    for (const auto& state : states)
        if (state.name == "quick-done" || state.name == "finished")
        {
            const auto view = std::make_unique<observatory::View> (observatory::Role::post);
            view->addToDesktop (juce::ComponentPeer::windowIsTemporary);
            view->setVisible (true);
            view->setSize (900, 600);
            view->setDomain (observatory::Domain::measure);
            view->restoreMeasureMode (0);
            view->readProductSnapshots = [] (auto&, auto&) { return false; };
            view->setMeasurePath (true, false, true);
            view->syncProductPanel (true);
            view->onSignalRequest = [] (bool, auto, auto) {};
            view->onMeasureRequest = [] (const auto&) { return false; };
            view->setSignalControls (71, true);
            view->setAutoSnapshot (state.shot);
            auto* run = view->findChildWithID ("measure-auto-run");
            for (int i = 0; run != nullptr && ! run->isEnabled() && i < 40; ++i) { juce::Thread::sleep (100); view->setSignalControls (71, true); }
            if (run == nullptr || ! run->isEnabled())
            {
                std::cerr << "AUTO cannot start again after " << state.name << " : showing " << int (view->isShowing())
                          << " : " << (run != nullptr ? run->getDescription() : juce::String ("no button")) << '\n';
                ok = false;
            }
        }
    // SOUND の始め方の 1 行は、出る 3 つの文とも、どの大きさでも欄に入る（「…」にしない）。
    for (const auto lang : { i18n::Language::english, i18n::Language::japanese })
        for (const auto& size : { std::array<int, 2> { 600, 400 }, std::array<int, 2> { 900, 600 } })
            for (int which = 0; which < 3; ++which)
            {
                const i18n::ScopedLanguage current (lang);
                const auto view = std::make_unique<observatory::View> (observatory::Role::post);
                view->setVisible (true);
                view->setSize (size[0], size[1]);
                view->setDomain (observatory::Domain::measure);
                view->restoreMeasureMode (1u);
                view->setMeasurePath (true, false, false);
                view->setMeasureSound ({}, which == 2 ? "Waiting for POST. Check playback"
                                                      : "POST can measure alone. To compare, choose PRE above; if none is listed, add PRE before POST.",
                                       which == 1 ? "POST -16.0 LUFS-M" : "");
                view->resized();
                const juce::Image image (juce::Image::ARGB, size[0], size[1], true, juce::SoftwareImageType());
                juce::Graphics g (image);
                text_style::ShownTextLog log;
                view->paintEntireComponent (g, false);
                bool found = false;
                for (const auto& text : log.texts())
                    if (text.contains (juce::String::fromUTF8 (u8"本の線")) || text.contains ("two lines"))
                    {
                        found = true;
                        if (log.hasOverwideLine (text))
                        {
                            std::cerr << "SOUND start line cut at " << size[0] << " : " << text << '\n';
                            ok = false;
                        }
                    }
                if (size[0] == 900 && ! found) { std::cerr << "SOUND start line missing at 900 : " << which << '\n'; ok = false; }
            }
    return ok;
}
}
