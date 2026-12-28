#pragma once

#include "HyphaUnavailableReason.h"
#include "HyphaComparisonSurfaceMaterial.h"
#include "HyphaReferenceStallNotice.h"
#include "HyphaTextStyle.h"
#include "HyphaTheme.h"
#include "app_compare/PostHelperRefControl.h"

// REFERENCE の入口。Kirin OS の曲がまだ無い（権利が無い・届いていない・起きていない）あいだは「何と比べますか」と
// 2 つの大きな入口を出す。曲を選んで使っている人に問題が起きた時は、起きた事・次にする事・大きな釦 1 つにする。
// 押した時は今ある釦の働き（APP のアプリ選び・OPEN REFERENCE）をそのまま呼ぶ。音・選択・保存は変えない。
namespace hypha::reference_ui
{
// 鳴っている・戻りの操作が残っている・Blind の間は今の画面のまま。
inline bool entryLeavesScreen (const State& state) noexcept
{
    return isBlindSession (state.blindPhase) || state.bSelected || state.audibleComparisonSlot != 0
        || state.switchingSlot != 0 || state.versionBlindArmed || state.heldAttenuationDb < 0.0;
}

// 権利はあるが Kirin OS が起きていない。次に押す 1 つは Kirin OS の側なので、そちらを主役にする。
inline bool kirinOsClosed (const State& state)
{
    return state.osAccess != os_access::State::unowned && ! state.osOnline
        && (! state.libraryReceived || state.checkStep == SourceStep::openKirinOs);
}

// B の目標の面。目標作りは Kirin OS の曲が無くても使えるので、入口で覆わない。
inline bool targetPage (const State& state) noexcept
{
    return state.targetsEnabled && state.separateComparisons && state.comparisonSlot == 3;
}

// まだ曲を使っていない人：「何と比べますか」を出す。
inline bool songNotUsable (const State& state)
{
    return ! entryLeavesScreen (state) && ! targetPage (state)
        && (state.osAccess == os_access::State::unowned || ! state.libraryReceived || kirinOsClosed (state));
}

// 選んである C の曲が使えない（返事が無い・file が無い等）。合っている曲（DAW の再生待ちを含む）と、
// 次の一手が Kirin OS の Reference を開く事でない時は、今の画面のまま。
inline bool songHasProblem (const State& state)
{
    if (entryLeavesScreen (state) || songNotUsable (state) || state.comparisonSlot != 2
        || ! state.separateComparisons || state.checkReady
        || (state.action.kind != ActionKind::openReference && state.action.kind != ActionKind::none))
        return false;
    if (preparationFailed (state.rolePreparation) || stallNotice (state, 2).shown()) return true;
    switch (state.checkStep)
    {
        case SourceStep::sourceChanged: case SourceStep::sourceFormatChanged: case SourceStep::sourceUnopenable:
        case SourceStep::sourceUnavailable: case SourceStep::savedChoiceUnavailable:
        case SourceStep::sourceRecordMismatch: case SourceStep::sourceRecordUnsupported:
        case SourceStep::publicationInvalid: case SourceStep::sourceDecodeFailed: case SourceStep::sourceRateDiffers:
        case SourceStep::sourceEmpty: case SourceStep::sourceLengthUnsupported:
            return true;
        default: return false;
    }
}

// 1 行目は起きた事、2 行目は次にする事（英語のキー。画面で訳す）。
struct EntryProblem { juce::String what, next; };

inline EntryProblem entryProblem (const State& state)
{
    const auto notice = stallNotice (state, 2);
    if (preparationFailed (state.rolePreparation) && notice.shown())
        return { notice.heading, "Check the file in Kirin OS. A stays live." };
    if (notice.shown()) return { notice.why, "Check the song in Kirin OS. A stays live." };
    return { stageHeading (state.checkStep, 2), stageOf (state.checkStep).detail };
}

enum class EntryMode { doors, songFirst, problem };

// 2 つ目の入口の下の 1 行（英語のキー。画面で訳す）。
inline juce::String entryChoiceReason (const State& state)
{
    if (state.osAccess == os_access::State::unowned) return "About Kirin OS: trial and purchase";
    return state.osOnline ? "Receiving from Kirin OS" : "Open Kirin OS";
}

class EntryChoice final : public juce::Component, public juce::SettableTooltipClient
{
public:
    std::function<void()> onApp, onSong, onOwner;

    EntryChoice()
    {
        setComponentID ("reference-entry-choice");
        app.setComponentID ("reference-entry-app");
        song.setComponentID ("reference-entry-song");
        owner.setComponentID ("reference-entry-owner");
        setOpaque (true);
        for (auto* door : { &app, &song, &owner })
        {
            door->setMouseCursor (juce::MouseCursor::PointingHandCursor);
            door->setWantsKeyboardFocus (true);
            addAndMakeVisible (*door);
        }
        app.onClick = [this] { if (onApp) onApp(); };
        song.onClick = [this] { if (onSong) onSong(); };
        owner.onClick = [this] { if (onOwner) onOwner(); };
    }

    // appRefusal：「アプリの音」が押せない理由（空なら押せる）。
    // reason：入口では 2 つ目の下の 1 行、問題の形では起きた事。nextStep：問題の形の 2 行目。
    void show (const presentation::Context& next, EntryMode shownMode, const juce::String& appRefusal,
               const juce::String& reason, const juce::String& nextStep, bool offerOwner)
    {
        const auto language = i18n::current();
        if (context == next && refusal == appRefusal && why == reason && owner.isVisible() == offerOwner
            && mode == shownMode && after == nextStep && shownLanguage == language)
            return;
        mode = shownMode;
        after = nextStep;
        song.setName (mode == EntryMode::problem ? "OPEN REFERENCE" : "Song in Kirin OS");
        app.setVisible (mode != EntryMode::problem);
        context = next;
        refusal = appRefusal;
        why = reason;
        shownLanguage = language;
        hypha::unavailable::set (app, refusal.isEmpty(), refusal);
        app.sub = refusal.isEmpty() ? "Sound playing in a music app or browser" : refusal;
        song.sub = mode == EntryMode::problem ? "" : "A song registered in Kirin OS";
        app.context = song.context = context;
        owner.setVisible (offerOwner);
        for (auto* door : { &app, &song })
        {
            const auto title = i18n::tr (door->getName());
            door->setTitle (title);
            door->setDescription (i18n::tr (door->sub));
        }
        owner.setTitle (i18n::tr (owner.getName()));
        song.setTooltip (i18n::tr (why));
        app.setTooltip (i18n::tr (app.sub));
        setTitle (i18n::tr (headline()));
        resized();
        repaint();
    }

    void resized() override
    {
        const bool large = getWidth() >= 720 && getHeight() >= 260;
        const int pad = getHeight() < 140 ? 3 : 8;
        auto area = getLocalBounds().reduced (pad);
        if (mode == EntryMode::songFirst) { layoutSongFirst (area, large); return; }
        if (mode == EntryMode::problem) { layoutProblem (large); return; }
        headingHeight = large ? 44 : getHeight() < 140 ? 18 : 28;
        const int reasonHeight = large ? 28 : getHeight() < 140 ? 15 : 20;
        const int gap = large ? 16 : getHeight() < 140 ? 3 : 8;
        const int free = juce::jmax (0, area.getHeight() - headingHeight - reasonHeight - gap);
        // 低い窓（300×200）は縦に積むと 28 を割るので、横に並べて理由の行を全幅にする。
        const bool columns = getWidth() >= 520 || free < 56 + gap;
        const int door = columns ? juce::jlimit (28, large ? 200 : 110, free)
                                 : juce::jlimit (28, 64, (free - gap) / 2);
        const int block = headingHeight + gap + (columns ? door : door * 2 + gap) + reasonHeight;
        area = area.withSizeKeepingCentre (juce::jmin (area.getWidth(), large ? 760 : 560),
                                           juce::jmin (area.getHeight(), block));
        heading = area.removeFromTop (headingHeight);
        area.removeFromTop (gap);
        juce::Rectangle<int> first, second;
        if (columns)
        {
            auto row = area.removeFromTop (door);
            first = row.removeFromLeft ((row.getWidth() - gap) / 2);
            row.removeFromLeft (gap);
            second = row;
        }
        else
        {
            first = area.removeFromTop (door);
            area.removeFromTop (gap);
            second = area.removeFromTop (door);
        }
        app.setBounds (first);
        song.setBounds (second);
        reasonArea = area.removeFromTop (reasonHeight);
        if (! columns || getWidth() >= 520) reasonArea = reasonArea.withX (second.getX()).withWidth (second.getWidth());
        if (owner.isVisible())
        {
            const auto font = minimumLabelFont (labelFont (context, typography::TextRole::unit,
                                                           typography::Composition::information), 12.0f);
            const int width = juce::jmin (reasonArea.getWidth() / 2,
                juce::roundToInt (std::ceil (text_style::shownWidth (font, owner.getName()))) + 16);
            owner.setBounds (reasonArea.removeFromRight (width));
            owner.context = context;
        }
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (BG);
        comparison_surface::paintQuietBody (g, getLocalBounds().toFloat(), 0.72f, 4.0f);
        const bool large = getWidth() >= 720 && getHeight() >= 260;
        auto font = labelFont (context, typography::TextRole::sectionTitle, typography::Composition::information);
        font = minimumLabelFont (font, large ? 28.0f : 15.0f);
        g.setFont (minimumLabelFont (font, large ? 28.0f : 15.0f));
        g.setColour (COL_OBSERVATORY_VALUE);
        if (mode != EntryMode::doors) text_style::drawLines (g, headline(), heading, juce::Justification::centred, 2);
        else text_style::drawEllipsized (g, question, heading, juce::Justification::centred);
        g.setFont (minimumLabelFont (labelFont (context, typography::TextRole::unit,
                                                typography::Composition::information), large ? 17.0f : 12.0f));
        g.setColour (COL_TEXT_SECONDARY);
        if (mode == EntryMode::doors) text_style::drawEllipsized (g, why, reasonArea, juce::Justification::centred);
        else if (mode == EntryMode::problem && ! reasonArea.isEmpty())
            text_style::drawLines (g, after, reasonArea, juce::Justification::centred, 2);
    }

private:
    juce::String headline() const
    {
        if (mode == EntryMode::problem) return why;
        return mode == EntryMode::songFirst ? "Start Kirin OS and your songs appear here." : question;
    }

    // 起きた事・次にする事・大きな釦 1 つ。低い窓では 2 行目を読み上げに回し、さらに低ければ横に並べる。
    void layoutProblem (bool large)
    {
        auto area = getLocalBounds().reduced (getHeight() < 140 ? 2 : 8);
        owner.setBounds ({});
        reasonArea = {};
        song.setDescription (i18n::tr (after));
        song.setTooltip (i18n::tr (headline()) + "\n" + i18n::tr (after));
        song.shown.clear();
        if (area.getHeight() < 50)
        {
            // 釦の字は切らない。残りの幅で起きた事を 2 行まで出す。
            const auto title = minimumLabelFont (labelFont (context, typography::TextRole::action,
                                                            typography::Composition::information), 15.0f);
            // 起きた事が 2 行に入らない幅（100%）では、釦を短い言い方にして起きた事を切らない。
            const auto words = minimumLabelFont (labelFont (context, typography::TextRole::sectionTitle,
                                                            typography::Composition::information), 15.0f);
            const auto beside = area.getWidth() - 4 - juce::jmin (area.getWidth() * 7 / 10,
                juce::roundToInt (std::ceil (text_style::shownWidth (title, song.getName()))) + 20);
            if (text_style::shownWrappedLineCount (headline(), words, beside) > 2) song.shown = "OPEN IN KIRIN OS";
            song.setBounds (area.removeFromRight (juce::jmin (area.getWidth() * 7 / 10,
                juce::roundToInt (std::ceil (text_style::shownWidth (title, song.drawn()))) + 20)));
            heading = area.withTrimmedRight (4);
            return;
        }
        const int button = large ? 72 : area.getHeight() >= 100 ? 44 : 28;
        const int gap = large ? 14 : area.getHeight() >= 100 ? 8 : 2;
        const auto font = minimumLabelFont (labelFont (context, typography::TextRole::sectionTitle,
                                                       typography::Composition::information), large ? 28.0f : 15.0f);
        const int room = area.getHeight() - button - gap;
        headingHeight = juce::jmin (room, juce::roundToInt (std::ceil (
            text_style::shownWrappedHeight (headline(), font, area.getWidth()))) + 4);
        const int second = room - headingHeight >= (large ? 30 : 18) ? juce::jmin (large ? 56 : 36, room - headingHeight) : 0;
        area = area.withSizeKeepingCentre (area.getWidth(), headingHeight + second + gap + button);
        heading = area.removeFromTop (headingHeight);
        reasonArea = area.removeFromTop (second);
        area.removeFromTop (gap);
        song.setBounds (area.withSizeKeepingCentre (juce::jmin (area.getWidth(), large ? 440 : 300), button));
    }

    // 大きな 1 行、大きな「Kirin OSの曲」、その下に小さく「アプリの音」。低い窓では横に並べる。
    void layoutSongFirst (juce::Rectangle<int> area, bool large)
    {
        const auto font = minimumLabelFont (labelFont (context, typography::TextRole::sectionTitle,
                                                       typography::Composition::information), large ? 28.0f : 15.0f);
        headingHeight = juce::jmin (area.getHeight() / 2,
            juce::roundToInt (std::ceil (text_style::shownWrappedHeight (headline(), font, area.getWidth()))) + 4);
        const int gap = large ? 14 : 3;
        const int free = area.getHeight() - headingHeight - gap;
        const bool stacked = free >= 40 + gap + 28;
        const int lower = large ? 44 : 28;
        const int main = stacked ? juce::jlimit (40, large ? 150 : 72, free - gap - lower)
                                 : juce::jlimit (28, 72, free);
        const int block = headingHeight + gap + main + (stacked ? gap + lower : 0);
        area = area.withSizeKeepingCentre (juce::jmin (area.getWidth(), large ? 560 : 440),
                                           juce::jmin (area.getHeight(), block));
        heading = area.removeFromTop (headingHeight);
        area.removeFromTop (gap);
        reasonArea = {};
        auto row = area.removeFromTop (main);
        if (stacked)
        {
            song.setBounds (row);
            area.removeFromTop (gap);
            app.setBounds (area.removeFromTop (lower).withSizeKeepingCentre (juce::jmin (area.getWidth(), 260), lower));
        }
        else
        {
            app.setBounds (row.removeFromRight (juce::jmax (90, row.getWidth() / 3)));
            row.removeFromRight (gap);
            song.setBounds (row);
        }
        owner.setBounds ({});
    }

    struct Door final : public juce::Button
    {
        Door (const char* english, juce::Colour hueIn, bool quietIn = false)
            : juce::Button (english), hue (hueIn), quiet (quietIn) {}
        juce::String drawn() const { return shown.isEmpty() ? getName() : shown; } // 狭い所の短い言い方。
        void paintButton (juce::Graphics& g, bool hover, bool down) override
        {
            const auto box = getLocalBounds().toFloat().reduced (1.0f);
            const bool on = isEnabled();
            const auto edge = on ? hue : COL_MUTED;
            if (quiet)
            {
                g.setColour (hasKeyboardFocus (false) || hover ? COL_NORMAL : COL_TEXT_SECONDARY);
                g.setFont (minimumLabelFont (labelFont (context, typography::TextRole::unit,
                                                        typography::Composition::information), 12.0f));
                text_style::drawEllipsized (g, getName(), getLocalBounds(), juce::Justification::centred);
                return;
            }
            const auto radius = juce::jmin (10.0f, box.getHeight() * 0.22f);
            g.setGradientFill (juce::ColourGradient (BG.interpolatedWith (edge, down ? 0.34f : hover ? 0.24f : 0.17f),
                box.getCentreX(), box.getY(), BG.interpolatedWith (edge, 0.04f), box.getCentreX(), box.getBottom(), false));
            g.fillRoundedRectangle (box, radius);
            g.setColour (edge.withAlpha (on ? (hover || hasKeyboardFocus (false) ? 1.0f : 0.78f) : 0.45f));
            g.drawRoundedRectangle (box, radius, hover || hasKeyboardFocus (false) ? 2.0f : 1.4f);
            const bool large = getHeight() >= 110;
            auto area = getLocalBounds().reduced (8, 2);
            const auto titleFont = minimumLabelFont (labelFont (context, typography::TextRole::action,
                typography::Composition::information), large ? 30.0f : getHeight() >= 60 ? 20.0f : 15.0f);
            const auto subFont = minimumLabelFont (labelFont (context, typography::TextRole::unit,
                typography::Composition::information), large ? 17.0f : 12.0f);
            // 説明の 1 行は入り切る時だけ出す（切れた字にしない。読み上げと tooltip には残る）。
            const bool described = getHeight() >= 46 && sub.isNotEmpty()
                && (large || text_style::shownWidth (subFont, sub) <= (float) area.getWidth());
            const int titleHeight = juce::roundToInt (titleFont.getHeight()) + 4;
            const int subLines = described ? (large ? 2 : 1) : 0;
            const int subHeight = subLines * (juce::roundToInt (subFont.getHeight()) + 3);
            auto text = area.withSizeKeepingCentre (area.getWidth(), juce::jmin (area.getHeight(), titleHeight + subHeight));
            g.setColour (on ? COL_NORMAL.interpolatedWith (edge, 0.25f) : COL_TEXT_SECONDARY);
            g.setFont (minimumLabelFont (titleFont, large ? 30.0f : getHeight() >= 60 ? 20.0f : 15.0f));
            text_style::drawEllipsized (g, drawn(), described ? text.removeFromTop (titleHeight) : area,
                                        juce::Justification::centred);
            if (described)
            {
                g.setFont (minimumLabelFont (subFont, large ? 17.0f : 12.0f));
                g.setColour (on ? COL_TEXT_SECONDARY : COL_NORMAL);
                if (subLines > 1) text_style::drawLines (g, sub, text, juce::Justification::centredTop, subLines);
                else text_style::drawEllipsized (g, sub, text, juce::Justification::centred);
            }
        }
        juce::Colour hue;
        bool quiet;
        juce::String sub, shown;
        presentation::Context context = presentation::defaultContext();
    };

    static constexpr const char* question = "What do you want to compare with?";
    Door app { "App audio", COL_SPECTRUM_DELTA_BR };
    Door song { "Song in Kirin OS", COL_FLORA_BR };
    Door owner { "ALREADY OWN IT?", COL_MUTED, true };
    presentation::Context context = presentation::defaultContext();
    i18n::Language shownLanguage = i18n::Language::english;
    juce::String refusal, why, after;
    juce::Rectangle<int> heading, reasonArea;
    EntryMode mode = EntryMode::doors;
    int headingHeight = 28;
};

// APP の側がまだ何も始めていない（押せば選ぶ一覧が開くか、2MIX でないので押せない）。
inline bool appEntryIdle (app_compare::PostAppSnapshot snapshot) noexcept
{
    using Phase = app_compare::PostAppSnapshot::Phase;
    using Reason = app_compare::PostHelperLifecycle::Reason;
    return snapshot.phase == Phase::idle && ! snapshot.awaitingAOutput && ! snapshot.volumeNeedsHand
        && snapshot.replacementFailure == Reason::none
        && (snapshot.reason == Reason::none || snapshot.reason == Reason::returned || snapshot.reason == Reason::stopped)
        && ! app_compare::showsAppReturnPending (snapshot);
}
}
