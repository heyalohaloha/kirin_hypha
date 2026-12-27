#include "MeasureLayout.h"
#include "MeasureHeadlineFont.h"
#include "StepWords.h"
#include "SignalTerminalStatus.h"
#include "AutoEndCopy.h"
#include "MeasureFrequencyText.h"
#include "SignalAnswer.h"
#include "../HyphaStopReasonWrap.h"
#include "AutoResponseHero.h"
namespace hypha::measure_face
{
namespace plot
{
juce::String waveName (Wave w)
{
    const auto say = [] (const char* ja, const char* en) {
        return i18n::current() == i18n::Language::japanese ? juce::String::fromUTF8 (ja) : juce::String (en);
    };
    switch (w)
    {
        case Wave::sine: return say (u8"正弦波", "Sine");
        case Wave::sweep: return say (u8"周波数スイープ", "Sweep");
        case Wave::twoTone: return say (u8"二音", "Two tones");
        case Wave::pink: return say (u8"ピンクノイズ", "Pink noise");
        case Wave::chirp: return say (u8"チャープ", "Chirp");
        case Wave::step: return say (u8"段差信号", "Step");
        case Wave::burst: return say (u8"短い信号", "Burst");
        case Wave::silence: return say (u8"無音", "Silence");
        case Wave::impulse: return say (u8"インパルス", "Impulse");
        case Wave::multi: return say (u8"複数の音", "Multi-tone");
    }
    return {};
}
#include "SignalHeroParts.h"
#include "SignalAnswerPainter.h"
}
// 種類ごとの「測ると何が分かるか」（短い 1 文）。
static const char* signalLearns (const juce::String& family)
{
    if (family == "RESPONSE") return "Shows how the level changes at each frequency.";
    if (family == "TIME") return "Shows how the sound changes over time.";
    if (family == "DYNAMICS") return "Shows how the output follows the input level.";
    if (family == "LEVEL x FREQ") return "Shows how the change differs by level and frequency.";
    if (family == "HARMONICS") return "Shows which harmonics (distortion) are added.";
    if (family == "STEREO") return "Shows how left and right change.";
    if (family == "LOUDNESS" || family == "LEVEL") return "Shows how the loudness changes.";
    return "Hypha sends a test sound and draws how the returned sound differs.";
}

// 測る前は値が無いので、図は描かない。次の 1 手と、測ると何が分かるかの短い 1 文だけ。
static void paintNoPreSignal (juce::Graphics& g, const presentation::Context& c, juce::Rectangle<int> room,
                              const juce::String& nextStep)
{
    using namespace plot;
    surface (g, room.reduced (0, 6));
    auto words = room.reduced (24, 0).withSizeKeepingCentre (room.getWidth() - 48, 96);
    g.setColour (gold);
    const auto face = labelFont (c, typography::TextRole::body, typography::Composition::visualization);
    float size = 21.0f, widest = 0.0f;
    for (; size > 14.0f; size -= 0.5f, widest = 0.0f)
    {
        for (const auto& row : juce::StringArray::fromLines (nextStep))
            widest = juce::jmax (widest, text_style::shownWidth (labelFont (face, size), row));
        if (widest <= (float) words.getWidth()) break;
    }
    g.setFont (labelFont (face, size));
    text_style::drawLines (g, nextStep, words.removeFromTop (60), juce::Justification::centred, 2);
    g.setColour (juce::Colour (0xffc9bba8));
    g.setFont (labelFont (labelFont (c, typography::TextRole::body), 15.0f));
    text_style::drawLines (g, i18n::tr ("Hypha sends a test sound and draws how the returned sound differs."),
                           words, juce::Justification::centred, 2);
}

void paintSignal (juce::Graphics& g, const presentation::Context& c, const SignalSnapshot& snapshot,
                  const MeasureLayout& standardLayout, const juce::String& fallback, int reservedHeader, int extraFooter, bool stoppedFamilyNotice)
{
    using namespace plot;
    const auto& s = snapshot.selection;
    auto layout = s.usable() ? standardLayout.compactSelectedSignalPlan() : standardLayout;
    if (extraFooter > 0)
    {
        layout.main = layout.main.withTrimmedBottom (extraFooter);
        layout.rail = layout.rail.withTrimmedBottom (extraFooter);
        layout.chart = layout.main.reduced (42, 23);
    }
    const bool familyRail = layout.showsFamilyStrip();
    auto measuredPlot = layout.planPlot();
    const bool blocked = stoppedFamilyNotice || snapshot.status.startsWith ("BLOCKED ");
    const auto terminalReason = signalTerminalTranslationKey (
        { snapshot.status.toRawUTF8(), snapshot.status.getNumBytesAsUTF8() });
    const bool japanese = i18n::current() == i18n::Language::japanese;
    const auto compactDelay = layout.main.getWidth() < 240 || layout.main.getHeight() < 120
        ? compactDelayTerminal (terminalReason) : std::string_view {};
    const auto terminalText = japanese ? terminalReason : signalTerminalEnglishText (terminalReason);
    // "PRESS 1 · −60 dBFS" does not say what to press: the sentence naming the button replaces it.
    const bool asks = snapshot.status.startsWith ("PRESS ") && fallback.isNotEmpty();
    // The button beside this text asks for the device buffer: say where to read it, as AUTO does.
    const bool choosing = deviceBufferBlock (snapshot.status) && fallback == i18n::tr (chooseDeviceBufferReason (snapshot.status));
    const auto caption = choosing ? fallback : asks ? fallback + stepWords (snapshot.status).note : blocked ? i18n::tr (MeasureLayout::compactBlockText (stoppedFamilyNotice ? juce::String (unverifiedStoppedCopy) : snapshot.status))
                       : ! compactDelay.empty()
                           ? i18n::tr (juce::String::fromUTF8 (compactDelay.data(), static_cast<int> (compactDelay.size())))
                                 + snapshot.status.substring (static_cast<int> (terminalReason.size()))
                       : ! terminalText.empty()
                           ? i18n::tr (juce::String::fromUTF8 (terminalText.data(), static_cast<int> (terminalText.size())))
                                 + snapshot.status.substring (static_cast<int> (terminalReason.size()))
                       : snapshot.status.isNotEmpty() ? localStatus (snapshot.status) : fallback;
    const auto next = juce::String::fromUTF8 (MeasureLayout::signalPlanNextStep (s.usable(), japanese));
    // A brief unavailable lease is not a verdict. Only report an observed
    // interruption. A current block or mute-tail release remains more urgent.
    const bool interrupted = snapshot.takeInterrupted && snapshot.results.empty()
        && (snapshot.status == "STOP" || snapshot.status.isEmpty());
    // A take that stopped on its own says why, then what the page asks for next.
    const bool cutShort = snapshot.endCause != 0 && ! stepWords (snapshot.status).muted;
    const auto guidance = cutShort ? signalStopGuidance (snapshot.endCause, snapshot.endChannels, japanese, asks || blocked ? caption : next)
        : interrupted ? i18n::tr ("Measurement interrupted. Check PRE and POST before measuring again.")
        : caption.isEmpty() ? next : caption;
    // Measure with the same face that will paint the actual words.
    const auto prose = displaySigns (guidance);
    const auto shown = text_style::shownText (prose);
    const auto required = [&] (const juce::Font& font, int width) {
        return text_style::stop_reason::completeHeight (shown, font, width); };
    const auto fits = [&] (const juce::Font& font, Box room) {
        return required (font, room.getWidth()) <= room.getHeight()
            || text_style::stop_reason::tightRows (shown, font, room.getWidth()).height() <= room.getHeight();
    };
    const auto fitBody = [&] (juce::Font font, Box room) {
        while (font.getHeight() > 12.0f && ! fits (font, room))
            font = labelFont (font, juce::jmax (12.0f, font.getHeight() - 0.5f));
        return font;
    };
    const auto drawGuidance = [&] (Box room, const juce::Font& face, juce::Justification align) {
        g.setFont (labelFont (face, face.getHeight()));
        // 狭い幅は語の途中で折らず「…なら」の後で折る。
        // 折るのは幅に入らない行だけ（先に理由が 1 行ある文まで 3 行にすると、最後の行が出なくなる）。
        auto rows = juce::StringArray::fromLines (shown);
        for (auto& row : rows)
            if (text_style::shownWidth (face, row) > room.getWidth())
                row = row.replace (juce::String::fromUTF8 (u8"なら「"), juce::String::fromUTF8 (u8"なら\n「"));
        const auto lines = rows.joinIntoString ("\n");
        if (required (face, room.getWidth()) > room.getHeight()
            && text_style::stop_reason::drawTightRows (
                g, text_style::stop_reason::tightRows (lines, face, room.getWidth()), room, align)) return;
        if (! blocked || ! text_style::stop_reason::drawIfBalanced (g, shown, room, room.getWidth(), align))
            text_style::drawLines (g, lines, room, align, juce::jmax (2, juce::StringArray::fromLines (lines).size()), text_style::LabelPolicy::fixed);
    };
    // 測る前の面は 2 行だけ：次に押す 1 つ（金・大）と、この信号で分かる事（白・1 段小）。同じ文は 2 回出さない。
    const bool before = s.usable() && ! blocked && ! cutShort && ! interrupted && snapshot.results.empty()
        && ! stepWords (snapshot.status).muted;
    const auto drawBefore = [&] (Box room) {
        const auto learn = i18n::tr (signalLearns (s.family));
        const auto body = labelFont (c, typography::TextRole::body);
        for (float size = 21.0f; size >= 12.0f; size -= 1.0f)
        {
            const auto one = labelFont (body, size), two = labelFont (body, juce::jmax (12.0f, size - 4.0f));
            const int first = required (one, room.getWidth());
            const int second = text_style::stop_reason::completeHeight (text_style::shownText (learn), two, room.getWidth());
            const int gap = size >= 16.0f ? 12 : 2;
            if (first + gap + second > room.getHeight() || (size > 12.0f && float (first) > size * 3.0f)) continue;
            auto block = room.withSizeKeepingCentre (room.getWidth(), first + gap + second);
            g.setColour (gold);
            drawGuidance (block.removeFromTop (first), one, juce::Justification::centred);
            block.removeFromTop (gap);
            g.setColour (juce::Colour (0xffeee5d6));
            g.setFont (labelFont (two, two.getHeight()));
            text_style::drawLines (g, learn, block, juce::Justification::centred, 2, text_style::LabelPolicy::fixed);
            return;
        }
        // 2 行が入らない高さでは、次の 1 手だけを残す。
        g.setColour (gold);
        drawGuidance (room, fitBody (body, room), juce::Justification::centred);
    };
    auto top = signalPlanHeading (layout, reservedHeader);
    const auto parts = juce::StringArray::fromTokens (snapshot.status, "/", "");
    // A plan the user chose is measured unlocked, so the lock says nothing about the answer.
    const auto answer = blocked ? std::nullopt : signal_answer::read (snapshot);
    bool shownMeasuredHeadline = false;
    if (answer && ! familyRail && layout.main.getHeight() >= 40)
    {
        const std::array<const char*, 3> titles { "Level difference", answer->loudness ? "PRE" : "THD (distortion)",
                                                  answer->loudness ? "POST" : "Highest measured frequency" };
        const auto shownParts = ! answer->loudness ? parts : juce::StringArray { parts[0].trim(),
            "THD " + number (answer->sent, 2) + " LUFS-M", number (answer->returned(), 2) + " LUFS-M" };
        const auto metricHeight = juce::jmin (48, layout.main.getHeight());
        auto row = layout.main.withRight (layout.rail.getRight()).withTrimmedLeft (layout.familyStrip().getWidth())
                       .removeFromTop (metricHeight);
        for (int i = 0; i < 3; ++i)
        {
            auto cell = row.removeFromLeft (row.getWidth() / (3 - i)).reduced (2, 0);
            const auto title = cell.removeFromTop (metricHeight - 21);
            g.setColour (muted);
            const auto baseTitleFont = labelFont (c, typography::TextRole::status);
            const auto largerTitle = labelFont (baseTitleFont, 15.0f);
            const auto titleSize = hypha::measure_face::measuredHeadlineTitleSize (c.logicalWidth, c.logicalHeight,
                title.getWidth(), title.getHeight(), text_style::shownWidth (largerTitle, titles[i]));
            g.setFont (labelFont (baseTitleFont, titleSize));
            text_style::drawLines (g, i18n::tr (titles[i]), title, juce::Justification::centred, 2);
            auto value = i == 1 ? shownParts[i].trim().substring (4) : shownParts[i].trim();
            value = displaySigns (value);
            const auto face = labelFont (c, typography::TextRole::readout, typography::Composition::visualization);
            auto size = 23.0f;
            while (size > 16.0f && text_style::shownWidth (labelFont (face, size), value) > cell.getWidth())
                size -= 1.0f;
            label (g, c, value, cell, gold, size, juce::Justification::centred);
        }
        measuredPlot = measuredPlot.withTrimmedTop (metricHeight);
        layout.main = layout.main.withTrimmedTop (metricHeight);
        layout.rail = layout.rail.withTrimmedTop (metricHeight);
        layout.chart = layout.main.reduced (42, 23);
        shownMeasuredHeadline = true;
    }
    const auto heading = japanese ? juce::String::fromUTF8 (u8"試験音の計画") : juce::String ("Test signal plan");
    if (! familyRail)
    {
        // A compact panel keeps its heading and the next useful operation.
        // All offered families remain selectable from PLAN, not miniaturized.
        auto room = measuredPlot;
        if (! s.usable()) room.setBottom (layout.controls.getBottom());
        const auto family = s.usable() ? juce::String (MeasureLayout::displayFamily (s.family)) : juce::String {};
        const auto body = labelFont (c, typography::TextRole::body);
        const auto titleFace = labelFont (c, typography::TextRole::readout, typography::Composition::visualization);
        const auto headingWidth = text_style::shownWidth (labelFont (titleFace, 15.0f), heading);
        const auto familyWidth = int (std::ceil (text_style::shownWidth (labelFont (titleFace, 13.0f), family))) + 6;
        const bool stacked = family.isNotEmpty() && room.getHeight() >= 32;
        // A longer notice can have the whole compact pane. The family name
        // then fits beside the heading in the part not reserved for PLAN.
        const bool share = stacked && ! fits (body, room.withTrimmedTop (16).reduced (0, 2))
            && headingWidth + float (familyWidth) + 4.0f <= float (top.getWidth());
        Box familyHeader;
        if (share) familyHeader = top.removeFromRight (familyWidth);
        label (g, c, heading, top, gold, 15);
        if (share) label (g, c, family, familyHeader, gold, 13, juce::Justification::centredRight);
        else if (stacked) label (g, c, family, room.removeFromTop (16), gold, 13, juce::Justification::centred);
        g.setColour (gold);
        const auto inset = fits (body, room.reduced (0, 2)) ? 2 : 0;
        const auto proseRoom = room.reduced (0, inset);
        if (shownMeasuredHeadline) return;
        if (before) drawBefore (proseRoom);
        else drawGuidance (proseRoom, fitBody (body, proseRoom), juce::Justification::centred);
        return;
    }
    if (! s.usable())
    {
        label (g, c, heading, top, gold, 15);
        g.setColour (juce::Colour (0xffc9bba8));
        g.setFont (labelFont (labelFont (c, typography::TextRole::action), 14.f));
        for (int i = 0; i < (int) std::size (MeasureLayout::families); ++i)
            text_style::drawLines (g, MeasureLayout::displayFamily (MeasureLayout::families[i]), layout.familyRow (i),
                                   juce::Justification::centred, 2);
        // Without a chosen plan, put the next step beside the family list,
        // not in the centre of the blank plot. Selected plans keep their plot.
        g.setColour (gold);
        const auto bodyRoom = layout.planPlot().reduced (18, 0);
        // PRE がまだ無い面は、送る音の形を薄く敷き、次の 1 手と、何が図になるかを言う。
        if (bodyRoom.getHeight() >= 200 && bodyRoom.getWidth() >= 360
            && (choosing || guidance == i18n::tr ("Insert Hypha PRE\nbefore the plug-in you want to measure.")
                || guidance == i18n::tr ("Press the box at the top right\nto pick the Hypha before your plug-in.")))
        {
            paintNoPreSignal (g, c, bodyRoom.withRight (layout.rail.getRight()), guidance); // 右の欄まで 1 枚に使う
            return;
        }
        drawGuidance (bodyRoom, fitBody (labelFont (c, typography::TextRole::body), bodyRoom),
                      juce::Justification::centredLeft);
        return;
    }
    if (answer && measuredPlot.getHeight() >= 150)
    {
        label (g, c, japanese ? juce::String::fromUTF8 (u8"測定結果") : juce::String ("Result"), top.removeFromLeft (92), gold, 18);
        label (g, c, sidedWords (signalAnswerSentence (*answer), answer->left), top.withRight (layout.rail.getRight()), gold, 18, juce::Justification::centred);
        surface (g, layout.main.withRight (measuredPlot.getRight()));
        paintSignalAnswer (g, c, *answer, measuredPlot);
        paintSignalAnswerCards (g, c, *answer, layout, double (s.segments.front().frames) / s.sampleRate, s.repeats);
        return;
    }
    label (g, c, heading, top.removeFromLeft (juce::jmin (210, top.getWidth() / 2)), gold, 18);
    label (g, c, MeasureLayout::displayFamily (s.family), top.removeFromRight (layout.rail.getWidth()), gold, 14);
    auto plotRoom = measuredPlot;
    constexpr int minimumChartRoom = 105;
    const auto oneLine = shownMeasuredHeadline ? juce::String {} : displaySigns (guidance.replace ("\n", " / "));
    const auto headerFace = labelFont (labelFont (c, typography::TextRole::readout,
                                                    typography::Composition::visualization), 13.0f);
    const bool running = stepWords (snapshot.status).muted; // what is happening now, as large as the ask
    const bool statusBand = ! before
        && (asks || running || blocked || cutShort || text_style::shownWidth (headerFace, oneLine) > top.getWidth());
    if (statusBand)
    {
        // Use the available width, reserve the exact wrapped text height,
        // and take those pixels from the plot without covering its scales.
        const auto maximum = juce::jmax (0, plotRoom.getHeight() - minimumChartRoom);
        // The sentence that asks for a press is one large line, as on AUTO's page.
        const auto preference = asks || running ? labelFont (labelFont (c, typography::TextRole::body), 18.0f)
                                     : g.getCurrentFont(); // same face as the family label, as before
        const auto face = fitBody (preference, plotRoom.withHeight (juce::jmax (0, maximum - 2)));
        const auto ordinary = required (face, plotRoom.getWidth());
        const auto tight = text_style::stop_reason::tightRows (shown, face, plotRoom.getWidth()).height();
        // A complete status reason is essential; the optional chart is not. Keep every
        // statement/next action in the current text, rather than clipping it to reserve a plot.
        if (ordinary + 2 > maximum && tight + 2 > maximum)
        {
            const auto fullRoom = plotRoom.reduced (0, 1);
            g.setColour (asks || running || blocked || cutShort ? gold : muted);
            drawGuidance (fullRoom, fitBody (preference, fullRoom), juce::Justification::centred);
            return;
        }
        const auto wanted = ordinary + 2 <= maximum ? ordinary : tight;
        const auto pixels = juce::jmin (maximum, juce::jmax (42, wanted + 2));
        const auto statusRoom = plotRoom.removeFromTop (pixels).reduced (0, 1);
        g.setColour (asks || running || blocked || cutShort ? gold : muted);
        drawGuidance (statusRoom, face, juce::Justification::centred);
    }
    else if (! before) label (g, c, oneLine, top, muted, 13, juce::Justification::centred);
    if (layout.chart.getWidth() < 150 || layout.chart.getHeight() < 52
        || (statusBand && plotRoom.getHeight() < minimumChartRoom))
    {
        if (before) drawBefore (plotRoom);
        return;
    }
    surface (g, layout.main.withRight (plotRoom.getRight()).withTop (plotRoom.getY()));
    // 測る前：波形は描かない（値が無い）。段が 2 つ以上の計画は、段の peak と時間だけを棒で出す。
    const bool stepped = s.segments.size() > 1;
    auto body = plotRoom.reduced (16, 6);
    if (before) drawBefore (stepped ? body.removeFromTop (juce::jmin (100, body.getHeight() / 2)) : body);
    const auto chart = body.withTrimmedTop (18).withTrimmedBottom (44);
    const bool chartless = ! stepped || chart.getHeight() < 24;
    const auto x = [&] (double f) { return float (chart.getX()) + float (chart.getWidth()) * float (f); };
    int floorDb = -60;
    double firstDb = 1.0;
    bool levelsDiffer = false;
    for (const auto& step : s.segments)
        if (step.wave != Wave::silence)
        {
            if (step.peakDbfs < floorDb) floorDb = int (12.0 * std::floor (juce::jmax (-120.0, step.peakDbfs) / 12.0));
            if (firstDb > 0.0) firstDb = step.peakDbfs;
            else levelsDiffer = levelsDiffer || std::abs (step.peakDbfs - firstDb) > 0.05;
        }
    double total = 0, elapsed = 0;
    for (const auto& step : s.segments) total += double (step.frames) / s.sampleRate;
    for (std::size_t i = 0; ! chartless && i < s.segments.size(); ++i)
    {
        const auto& step = s.segments[i];
        const auto start = elapsed;
        elapsed += double (step.frames) / s.sampleRate;
        const auto l = x (start / total), r = x (elapsed / total);
        const auto ink = i == s.focus ? gold : gold.withMultipliedAlpha (0.55f);
        const auto height = step.wave == Wave::silence ? 0.0f
            : float (chart.getHeight()) * float (juce::jlimit (0.08, 1.0, 1.0 - step.peakDbfs / floorDb));
        const juce::Rectangle<float> bar (l + 1.0f, float (chart.getBottom()) - height, juce::jmax (1.0f, r - l - 2.0f), height);
        g.setColour (ink.withAlpha (0.14f));
        g.fillRect (bar);
        line (g, { bar.getX(), bar.getY() }, { bar.getRight(), bar.getY() }, ink, 2.f);
        // レベルは右の欄か下の釦の 1 か所。段で違う時だけ、段の上に数字を添える。
        if (levelsDiffer && step.wave != Wave::silence && r - l >= 46)
            label (g, c, number (step.peakDbfs, 0), { int (l), int (bar.getY()) - 18, int (r - l), 16 },
                   muted, 12, juce::Justification::centred);
        const Box name { int (l), chart.getBottom() + 3, int (r - l), 20 };
        if (r - l >= 46) label (g, c, waveName (step.wave), name, ink, 15, juce::Justification::centred);
        if (r - l >= 72)
            label (g, c, number (start, 2) + juce::String::fromUTF8 (u8"–") + number (elapsed, 2) + " s", name.translated (0, 18),
                   muted, 12, juce::Justification::centred);
    }
    const auto& focus = s.segments[s.focus];
    // 下の操作列にレベルの釦がある幅では、右の欄にレベルを重ねて出さない。
    const bool levelOnButton = ! s.passive() && ! running && ! blocked && layout.controls.getWidth() >= 600;
    const auto statistic = [&] (int i, const juce::String& title, juce::String value, juce::String unit) {
        const auto area = layout.row (i, levelOnButton ? 2 : 3).withTrimmedLeft (layout.planInset());
        surface (g, area);
        g.setColour (grid);
        g.drawRoundedRectangle (area.toFloat().reduced (0.5f), 4.f, 1.f);
        auto text = area.withSizeKeepingCentre (area.getWidth() - 14, juce::jmin (46, area.getHeight()));
        label (g, c, i18n::tr (title), text.removeFromTop (18), muted, 13);
        const int suffix = unit.isEmpty() ? 0 : unit == "s" ? 18 : 40;
        // 長い信号の名は字を下げて全部出す（「周波数…」で切らない）。
        const auto room = float (text.getWidth() - suffix - 4);
        const auto body = labelFont (c, typography::TextRole::body);
        int size = 21;
        while (size > 12 && text_style::shownWidth (labelFont (body, float (size)), value) > room) --size;
        label (g, c, value, text.withTrimmedRight (suffix), gold, size);
        if (suffix) label (g, c, unit, text.removeFromRight (suffix), muted, 13);
    };
    statistic (0, japanese ? juce::String::fromUTF8 (u8"試験音の長さ") : juce::String ("Duration"), number (total, 2), "s");
    statistic (1, japanese ? juce::String::fromUTF8 (u8"選択信号") : juce::String ("Signal"), waveName (focus.wave), {});
    if (levelOnButton) return;
    const auto* level = i18n::current() == i18n::Language::japanese ? "SIGNAL family: LEVEL" : "LEVEL";
    if (focus.wave == Wave::silence) statistic (2, level, juce::String::fromUTF8 (u8"—"), {});
    else statistic (2, level, number (focus.peakDbfs), "dBFS");
}

bool paintSignalPresentation (juce::Graphics& g, Box body, Box content, const presentation::Context& c,
                              const juce::String& caption, const KirinMeasureAbView* ab,
                              const MeasurePresentation& view, bool resultCanBeSaved, int savedSignalHeader)
{
    const auto layout = MeasureLayout (content);
    auto series = layout;
    series.header = signalPlanHeading (layout, savedSignalHeader);
    if (paintSeries (g, c, view.signal, series)) return true;
    if (! (view.signal.viewingPlan && view.signal.selection.usable())
        && ab != nullptr && (ab->current_count != 0 || ab->current_harmonics.measured_mask != 0)) return false;
    // Before the first path observation a supplied status is the only evidence.
    const auto guidance = view.pathState.isEmpty() && caption.isNotEmpty()
        ? i18n::tr (caption.upToFirstOccurrenceOf (". Use SOUND", false, false))
        : view.disabledReason.isNotEmpty() ? i18n::tr (view.disabledReason) : caption;
    const auto header = resultCanBeSaved ? savedSignalHeader
        : signalPlanUsesHeader (body.reduced (8).getWidth()) && ! view.signal.selection.passive() ? signalPlanHeaderWidth : 0;
    paintSignal (g, c, view.signal, layout, guidance, header, view.signalExtraFooter, view.stoppedFamilyNotice);
    return true;
}
}
