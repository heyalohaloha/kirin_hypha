// Included after AutoInventoryPainter.cpp, whose helpers it shares.
#include "SoundHero.h"
namespace hypha::measure_face
{
namespace plot
{
// SOUND の色はどの幅でも同じ：PRE は灰ベージュ、POST は金、差（POST − PRE）は水色（VISUAL_BAR の 5）。
const juce::Colour preInk { COL_SPECTRUM_PRE }, deltaInk { COL_SPECTRUM_DELTA };
void soundCurve (juce::Graphics& g, const std::vector<Dot>& at, juce::Colour ink, float width)
{
    if (at.empty()) return;
    g.setColour (ink);
    if (at.size() < 2) { g.fillEllipse (juce::Rectangle<float> (4.f, 4.f).withCentre (at.front())); return; }
    const auto curve = response_hero::smooth (at);
    for (const auto& [alpha, spread] : { std::pair { 0.07f, 10.f }, std::pair { 0.18f, 3.2f }, std::pair { 1.f, 0.f } })
    {
        g.setColour (ink.withMultipliedAlpha (alpha));
        g.strokePath (curve, juce::PathStrokeType (width + spread, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
}
juce::String soundWords (const char* japanese, const char* english)
{
    return i18n::current() == i18n::Language::japanese ? juce::String::fromUTF8 (japanese) : juce::String (english);
}
void soundLegend (juce::Graphics& g, const presentation::Context& c, Box& crown)
{
    for (const auto& [name, ink] : { std::pair { "POST", gold }, std::pair { "PRE", preInk } })
    {
        auto slot = crown.removeFromRight (74);
        line (g, { float (slot.getX()), float (slot.getCentreY()) }, { float (slot.getX() + 20), float (slot.getCentreY()) }, ink, 2.2f);
        faceLabel (g, c, name, slot.withTrimmedLeft (26), ink, 14);
    }
}
// Before the first shared 400 ms: the same room as the result, the one thing to do, and no value.
// postNow: PRE が無い間も分かる POST の今の値（"-16.0"）。空なら、まだ音が無い。
void paintSoundPreview (juce::Graphics& g, Box area, const presentation::Context& c, const juce::String& todo,
                        const juce::String& postNow)
{
    auto header = area.removeFromTop (30).reduced (8, 0);
    // 「再生を待っている」は真ん中の案内が言う。上は面の名だけにして、同じ事を 2 度言わない。
    const auto text = todo == "Waiting for POST. Check playback" ? juce::String ("SOUND") : i18n::tr (todo);
    const auto base = labelFont (c, typography::TextRole::readout, typography::Composition::visualization);
    auto size = 18;
    while (size > 13 && text_style::shownWidth (labelFont (base, float (size + faceUp (c))), text) > float (header.getWidth())) --size;
    faceLabel (g, c, text, header, gold, size);
    auto rail = area.removeFromRight (158).reduced (4, 2);
    const auto height = (rail.getHeight() - 6) / 2;
    for (const auto& name : { soundWords (u8"出力 POST", "Out  POST"), soundWords (u8"入力 PRE", "In  PRE") })
    {
        const bool known = postNow.isNotEmpty() && name.endsWith ("POST");
        card (g, c, rail.removeFromTop (height), name, known ? postNow + " LUFS" : juce::String::fromUTF8 (u8"—"), {}, false,
              known ? soundWords (u8"直近の 400 ms", "last 400 ms") : juce::String());
        rail.removeFromTop (6);
    }
    auto main = area.reduced (4, 2);
    surface (g, main);
    auto crown = main.removeFromTop (54).reduced (16, 4);
    soundLegend (g, c, crown);
    auto room = main.reduced (50, 24);
    for (int i = 0; i < 4; ++i)
    {
        const auto y = float (room.getY()) + float (room.getHeight()) * float (i) / 3.f;
        line (g, { float (room.getX()), y }, { float (room.getRight()), y }, grid.withAlpha (0.30f), 0.7f);
    }
    // Without PRE, playing alone draws nothing here: the condition comes first, in one short line.
    const bool noPre = todo.startsWith ("POST can measure alone");
    auto middle = room.withSizeKeepingCentre (room.getWidth(), 66);
    faceLabel (g, c, postNow.isNotEmpty() ? soundWords (u8"PRE を選択すると、2 本の線が出ます。", "Choose a PRE and two lines are drawn here.")
                   : noPre ? soundWords (u8"PRE を選択して再生すると、2 本の線が出ます。", "Choose PRE and play your DAW: two lines are drawn here.")
                           : soundWords (u8"再生すると、2 本の線が出ます。", "Play your DAW and two lines are drawn here."),
               middle.removeFromTop (36), gold, 21, juce::Justification::centred);
    faceLabel (g, c, soundWords (u8"プラグインの前（PRE）と後（POST）の音量です。", "The loudness before (PRE) and after (POST) your plug-ins."),
               middle, muted, 15, juce::Justification::centred);
}
}
// 一番小さい画面は図を置けないので、直近の PRE・POST・差の 3 つの数を大きく出す。
bool paintSoundNumbers (juce::Graphics& g, Box area, const presentation::Context& c, const KirinMeasureSoundView& view)
{
    using namespace plot;
    const auto f = sound_hero::figure (view);
    if (! f.last) return false;
    surface (g, area);
    auto room = area.reduced (8, 6);
    const auto title = room.removeFromTop (juce::jmin (20, room.getHeight() / 3));
    faceLabel (g, c, "SOUND", title, gold, 14);
    faceLabel (g, c, "400 ms", title, muted, 12, juce::Justification::centredRight);
    const auto signedText = [] (double v) {
        return (sound_hero::same (v) ? juce::String() : juce::String::fromUTF8 (v > 0. ? "+" : u8"−")) + sound_hero::amount (v); };
    const auto level = [&] (double v) {
        return (v < 0. && ! sound_hero::same (v) ? juce::String::fromUTF8 (u8"−") : juce::String()) + sound_hero::amount (v); };
    const std::array<std::tuple<const char*, juce::String, const char*, juce::Colour>, 3> entries {{
        { "PRE", level (f.last->pre), "LUFS", preInk }, { "POST", level (f.last->post), "LUFS", gold },
        { u8"POST − PRE", signedText (f.last->delta), "LU", deltaInk } }};
    const auto width = room.getWidth() / 3;
    for (const auto& [name, value, unit, ink] : entries)
    {
        auto cell = room.removeFromLeft (width);
        faceLabel (g, c, juce::String::fromUTF8 (name), cell.removeFromTop (cell.getHeight() / 4), ink, 13,
                   juce::Justification::centred);
        const auto under = cell.removeFromBottom (cell.getHeight() / 3);
        g.setColour (ink);
        g.setFont (monoFont (c, typography::TextRole::primaryValue, typography::Composition::visualization));
        text_style::drawText (g, value, cell, juce::Justification::centred, false);
        faceLabel (g, c, unit, under, muted, 12, juce::Justification::centred);
    }
    return true;
}

bool paintSoundHero (juce::Graphics& g, Box area, const presentation::Context& c, const KirinMeasureSoundView& view, const juce::String& status,
                     const juce::String& caption)
{
    using namespace plot;
    // 図（POST − PRE の推移）が入らない高さだけ数字の面にする。入る大きさは従来の図。
    if (area.getHeight() < 135) return paintSoundNumbers (g, area, c, view);
    if (area.getWidth() < 600 || area.getHeight() < 320) return false;
    if (view.count == 0)
    {
        const auto postNow = caption.startsWith ("POST ") && caption.endsWith (" LUFS-M")
            ? caption.substring (5).upToFirstOccurrenceOf (" ", false, false) : juce::String();
        paintSoundPreview (g, area, c, status.isEmpty() ? juce::String ("Waiting for POST. Check playback") : status, postNow);
        return true;
    }
    const auto f = sound_hero::figure (view);
    if (! f.last) return false;
    const bool finished = status.startsWith ("Measurement complete at ");
    const auto say = soundWords;
    const auto plus = [] (double v) { return (v > 0. && ! sound_hero::same (v) ? juce::String ("+") : v < 0. && ! sound_hero::same (v) ? juce::String::fromUTF8 (u8"−") : juce::String()) + sound_hero::amount (v); };
    const auto big = plus (f.last->delta) + " LU";

    // 差は大きい数字 1 か所。上の行は、終わった測定の知らせがある時だけ使う。
    if (finished)
        faceLabel (g, c, i18n::tr (status), area.removeFromTop (30).reduced (8, 0), muted, 14, juce::Justification::centredRight);

    auto rail = area.removeFromRight (158).reduced (4, 2);
    const auto cardHeight = (rail.getHeight() - 6) / 2;
    const auto entry = [&] (const juce::String& name, const juce::String& value, const juce::String& under) {
        card (g, c, rail.removeFromTop (cardHeight), name, value, {}, false, under);
        rail.removeFromTop (6);
    };
    const auto window = sound_hero::recent (f.last->ago) ? juce::String()
        : i18n::current() == i18n::Language::japanese ? sound_hero::age (f.last->ago) + juce::String::fromUTF8 (u8" 秒前の 400 ms")
                                                     : "400 ms, " + sound_hero::age (f.last->ago) + " s ago";
    entry (say (u8"出力 POST", "Out  POST"), number (f.last->post, 1) + " LUFS", window);
    entry (say (u8"入力 PRE", "In  PRE"), number (f.last->pre, 1) + " LUFS", window);

    auto main = area.reduced (4, 2);
    surface (g, main);
    auto crown = main.removeFromTop (54).reduced (16, 4);
    soundLegend (g, c, crown);
    const auto bigFont = labelFont (labelFont (c, typography::TextRole::readout, typography::Composition::visualization), float (44 + faceUp (c)));
    const auto bigWidth = int (std::ceil (text_style::shownWidth (bigFont, big))) + 8;
    faceLabel (g, c, big, crown.removeFromLeft (juce::jmin (bigWidth, crown.getWidth())), deltaInk, 44);
    crown.removeFromLeft (10);
    faceLabel (g, c, sound_hero::headline (f.last->delta, f.last->ago, finished), crown, deltaInk, 18);

    main.removeFromLeft (50); main.removeFromRight (14);
    const auto axis = main.removeFromBottom (24);
    const auto lower = main.removeFromBottom (main.getHeight() * 27 / 100).toFloat();
    // 下の図が何かは、その図のすぐ上に書く（2 つの目盛は離したまま）。
    auto gap = main.removeFromBottom (24);
    line (g, { float (gap.getX()), float (gap.getCentreY()) }, { float (gap.getX() + 20), float (gap.getCentreY()) }, deltaInk, 2.0f);
    faceLabel (g, c, juce::String::fromUTF8 (u8"POST − PRE · LU"), gap.withTrimmedLeft (26), deltaInk, 13);
    const auto upper = main.toFloat();
    const auto x = [&] (double ago) { return upper.getRight() - float (ago / 6.) * upper.getWidth(); };
    const auto levelY = [&] (double v) { return upper.getY() + float ((f.high - v) / (f.high - f.low)) * upper.getHeight(); };
    const auto deltaY = [&] (double v) { return lower.getY() + float ((f.limit - v) / (2. * f.limit)) * lower.getHeight(); };
    const auto tick = [&] (float y, const juce::String& words, bool strong) {
        line (g, { upper.getX(), y }, { upper.getRight(), y }, strong ? deltaInk.withAlpha (0.48f) : grid.withAlpha (0.42f), strong ? 1.1f : 0.7f);
        faceLabel (g, c, words, { juce::roundToInt (upper.getX()) - 50, juce::roundToInt (y) - 9, 44, 18 }, strong ? deltaInk : muted, 13, juce::Justification::centredRight);
    };
    const auto step = f.high - f.low > 42. ? 12. : 6.;
    for (auto v = f.low; v <= f.high + 0.01; v += step) tick (levelY (v), number (v, 0), false);
    for (const auto v : { f.limit, 0., -f.limit }) tick (deltaY (v), v == 0. ? juce::String ("0 LU") : (v > 0. ? "+" : "") + number (v, 0), v == 0.);
    for (int ago = 6; ago >= 0; ago -= 2)
    {
        for (const auto& room : { upper, lower })
            line (g, { x (ago), room.getY() }, { x (ago), room.getBottom() }, grid.withAlpha (0.30f), 0.7f);
        faceLabel (g, c, ago > 0 ? juce::String::fromUTF8 (u8"−") + juce::String (ago) + " s" : finished ? say (u8"終了", "End") : say (u8"現在", "Now"),
                   { juce::roundToInt (x (ago)) - (ago == 0 ? 52 : 24), axis.getY() + 3, ago == 0 ? 60 : 48, 18 }, muted, 13,
                   ago == 0 ? juce::Justification::centredRight : juce::Justification::centred);
    }
    for (const auto& run : f.runs)
    {
        std::vector<Dot> pre, post, delta;
        for (const auto& r : run)
        {
            pre.push_back ({ x (r.ago), levelY (r.pre) });
            post.push_back ({ x (r.ago), levelY (r.post) });
            delta.push_back ({ x (r.ago), deltaY (r.delta) });
        }
        if (run.size() > 1)
        {
            // The distance itself: the space between what went in and what came out.
            auto between = response_hero::smooth (post);
            auto back = pre; std::reverse (back.begin(), back.end());
            between.lineTo (back.front().x, back.front().y);
            juce::Path under = response_hero::smooth (pre);
            juce::PathFlatteningIterator walk (under, {}, 0.3f);
            std::vector<Dot> steps { pre.front() };
            while (walk.next()) steps.push_back ({ walk.x2, walk.y2 });
            for (auto at = steps.rbegin(); at != steps.rend(); ++at) between.lineTo (at->x, at->y);
            between.closeSubPath();
            const auto span = between.getBounds();
            g.setGradientFill (juce::ColourGradient (deltaInk.withAlpha (0.22f), 0.f, span.getBottom(),
                                                     deltaInk.withAlpha (0.07f), 0.f, span.getY(), false));
            g.fillPath (between);
            auto strip = response_hero::smooth (delta);
            strip.lineTo (delta.back().x, deltaY (0.)); strip.lineTo (delta.front().x, deltaY (0.)); strip.closeSubPath();
            g.setColour (deltaInk.withAlpha (0.18f)); g.fillPath (strip);
        }
        soundCurve (g, post, gold, 2.2f);
        soundCurve (g, pre, preInk, 1.25f); // PRE は上に細く：同じ値でも 2 本とも見える
        soundCurve (g, delta, deltaInk, 1.8f);
    }
    for (const auto& [y, ink] : { std::pair { levelY (f.last->pre), preInk }, std::pair { levelY (f.last->post), gold }, std::pair { deltaY (f.last->delta), deltaInk } })
    {
        g.setColour (ink.withAlpha (0.22f)); g.fillEllipse (juce::Rectangle<float> (15.f, 15.f).withCentre ({ x (f.last->ago), y }));
        g.setColour (ink); g.fillEllipse (juce::Rectangle<float> (7.f, 7.f).withCentre ({ x (f.last->ago), y }));
    }
    return true;
}
}
