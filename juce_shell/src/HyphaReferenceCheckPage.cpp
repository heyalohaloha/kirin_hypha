#include "HyphaReferenceNavigationModel.h"
#include "HyphaReferenceCueSummary.h"
#include "HyphaReferenceVersionPage.h"
#include "HyphaReferenceVisuals.h"
#include "HyphaMainFrame.h"
#include "HyphaSurfaceMaterial.h"
#include "HyphaTheme.h"
#include "HyphaTextStyle.h"
#include "HyphaReferenceHelpText.h"
#include "HyphaLanguage.h"

#include <algorithm>

// C（CHECK）は Check を一つ選び、主の比較と再生方法を出す。詳しい比較と時間軸は表示だけを開閉する。
// V の選択は V の画面にだけ出す。C はいずれの大きさでもそのまま使う。
namespace hypha::reference_ui
{
bool Component::versionPage() const noexcept
{
    return current.separateComparisons && current.comparisonSlot == 1 && ! isBlindSession (current.blindPhase);
}

bool Component::checkPage() const noexcept
{
    if (current.comparisonSlot != 2) return false;
    // The 150% C chart uses C's own selectors, not the legacy compact C/B selector.
    // Do not widen rolePage(): B and V retain their established layouts.
    return rolePage() || (current.separateComparisons
        && presentationContext.density == observatory::Density::standard
        && ! isBlindSession (current.blindPhase));
}

void Component::chooseTab (const juce::String& checkId)
{
    // 役を押した直後で、描いている画面が古い（今の画面と違う）ときのタブは捨てる（その間に画面は描き直される）。
    if (pageCurrent && ! pageCurrent (current.comparisonSlot)) return;
    // V の項目は見るものだけを替える（音も C の選択も変えない）。
    if (versionPage()) { versionDetailsOpen = true; versionTab = checkId; setState (current); return; }
    // 同じ曲のまま Check を替える（その Check に同じ曲が無ければ最初の曲）。
    const auto song = current.checkId.fromFirstOccurrenceOf ("/", false, false);
    const auto groups = checkGroups (current.checks);
    juce::String source, previousSong;
    if (const auto* previous = currentGroup (groups, current.checkId))
        for (const auto& option : previous->songs)
            if (option.id == current.checkId)
            {
                source = option.sourceIdentityKey;
                if (song.isNotEmpty() && option.label != "NO SOURCE IN KIRIN OS") previousSong = option.label;
                break;
            }
    checkChangeNotice.clear();
    for (const auto& group : groups)
        if (group.checkId == checkId && ! group.songs.empty())
        {
            auto chosen = group.songs.front().id;
            bool found = false;
            for (const auto& option : group.songs)
                if ((source.isNotEmpty() && source == option.sourceIdentityKey)
                    || (source.isEmpty() && option.sourceIdentityKey.isEmpty() && song.isNotEmpty()
                        && option.id.fromFirstOccurrenceOf ("/", false, false) == song))
                { chosen = option.id; found = true; break; }
            const auto& nextSong = group.songs.front().label;
            if (! found && chosen != current.checkId && chosen.fromFirstOccurrenceOf ("/", false, false).isNotEmpty()
                && nextSong.isNotEmpty() && nextSong != "NO SOURCE IN KIRIN OS")
                checkChangeNotice = { previousSong, nextSong, chosen, checkChangeClock() };
            if (onSelectCheck) onSelectCheck (chosen);
            repaint();
        }
}

void Component::configureCheckPage()
{
    checkTabs.onChoose = [this] (const juce::String& checkId) { chooseTab (checkId); };
    addChildComponent (checkTabs);
    checkChooser.setLookAndFeel (&selectorLookAndFeel);
    checkChooser.setComponentID ("reference-check-choice");
    checkChooser.setTitle ("Check");
    checkChooser.setTooltip (help_text::checkTabs);
    checkChooser.setColour (juce::ComboBox::textColourId, COL_NORMAL);
    checkChooser.setColour (juce::ComboBox::arrowColourId, COL_FLORA);
    checkChooser.onChange = [this]
    {
        const auto groups = checkGroups (current.checks);
        const auto index = checkChooser.getSelectedId() - 1;
        if (versionPage())
        {
            const auto& tabs = versionTabs();
            if (index >= 0 && index < static_cast<int> (tabs.size())) chooseTab (tabs[static_cast<size_t> (index)].id);
            return;
        }
        if (index >= 0 && index < static_cast<int> (groups.size())) chooseTab (groups[static_cast<size_t> (index)].checkId);
    };
    addChildComponent (checkChooser);
    detailsButton.setComponentID ("reference-check-details");
    detailsButton.setTitle ("Details");
    detailsButton.setTooltip ("Show or hide details without changing the sound or comparison.");
    detailsButton.onClick = [this]
    {
        if (chartMenuEntry())
        {
            openCompactChartMenu();
            return;
        }
        if (versionPage()) versionDetailsOpen = ! versionDetailsOpen;
        else detailsOpen = ! detailsOpen;
        setState (State (current));
    };
    addChildComponent (detailsButton);
    checkSongBox.setLookAndFeel (&selectorLookAndFeel);
    checkSongBox.setComponentID ("reference-check-song");
    checkSongBox.setTitle ("C Song");
    checkSongBox.setTooltip ("Choose the song C plays for this Check. A stays the current DAW input.");
    checkSongBox.setDescription (checkSongBox.getTooltip());
    checkSongBox.setColour (juce::ComboBox::backgroundColourId, kFieldFill.withAlpha (0.94f));
    checkSongBox.setColour (juce::ComboBox::outlineColourId, COL_MUTED.withAlpha (0.46f));
    checkSongBox.setColour (juce::ComboBox::textColourId, COL_NORMAL);
    checkSongBox.setColour (juce::ComboBox::arrowColourId, COL_FLORA.withAlpha (0.84f));
    checkSongBox.onChange = [this]
    {
        const auto groups = checkGroups (current.checks);  // group は groups の中を指すので先に持つ
        const auto* group = currentGroup (groups, current.checkId);
        if (group == nullptr) return;
        const auto id = selectedOptionId (checkSongBox, group->songs);
        checkChangeNotice.clear();
        if (id.isNotEmpty() && onSelectCheck) onSelectCheck (id);
    };
    addChildComponent (checkSongBox);
    matchButton.setComponentID ("reference-match");
    matchButton.setTitle ("Match C to A again");
    matchButton.onClick = [this] { requestCheckMatch(); };
    addChildComponent (matchButton);
    // CUE／SONG は比べる値だけを替える（音・MATCH は変えない）。役を押した直後の古い画面の押しは捨てる。
    songSwitch.onChoose = [this] (bool song)
    { if ((! pageCurrent || pageCurrent (current.comparisonSlot)) && onSetCheckSong) onSetCheckSong (song); };
    addChildComponent (songSwitch);
}

void Component::syncCheckPage (bool blindSession)
{
    const bool page = checkPage();
    const bool compact = presentationContext.referenceCheck && ! page && ! blindSession
        && (! detailedLayout() || presentationContext.density == observatory::Density::observatory);
    const bool vPage = versionPage();
    const bool wide = detailedLayout();
    const bool ja = i18n::current() == i18n::Language::japanese;
    const auto prefix = [ja] (juce::ComboBox& box, bool show, const char* en, const char* jp) {
        box.getProperties().set (ReferenceSelectorLookAndFeel::inlinePrefix,
                                 show ? (ja ? juce::String::fromUTF8 (jp) : juce::String (en)) : juce::String());
    };
    const bool wideC = wide && current.separateComparisons && current.comparisonSlot == 2 && ! blindSession;
    prefix (versionBox, wide && vPage, "VERSION", u8"Version");
    versionBox.setTitle (i18n::tr ("V Version"));
    prefix (checkChooser, wide && (vPage || page) && ! blindSession, "VIEW", u8"表示");
    prefix (presetBox, wideC, "SET", u8"セット");
    prefix (checkSongBox, wideC, "SONG", u8"曲");
    prefix (checkBox, wideC && ! page, "SONG", u8"曲");
    const bool compactCheck = presentationContext.referenceCompact && presentationContext.referenceCheck && ! blindSession;
    const auto groups = checkGroups (current.checks);
    const auto* group = currentGroup (groups, current.checkId);
    // V の項目は C の CHECK SET と切り離す。C は CHECK セットの順。
    std::vector<CheckTabs::Tab> tabs;
    if (vPage)
        for (const auto& tab : versionTabs()) tabs.push_back ({ tab.id, tab.label });
    else
        for (const auto& item : groups) tabs.push_back ({ item.checkId, item.label });
    if (vPage && findVersionTab (versionTab) == nullptr) versionTab = "v-tone";
    checkChooser.setTooltip (vPage ? help_text::versionTabs : help_text::checkTabs);
    // Where C's songs come from is told only once that is a fact.
    checkSongBox.setTooltip (! vPage && current.comparisonSlot == 2 && current.libraryReceived && group != nullptr
        ? "Choose the song C plays from the Kirin OS CHECK. A stays the current DAW input."
        : "Choose the song C plays for this Check. A stays the current DAW input.");
    checkSongBox.setDescription (checkSongBox.getTooltip());
    const auto* versionChoice = vPage ? findVersionTab (versionDetailsOpen ? versionTab : "v-tone") : nullptr;
    const auto sameSection = versionChoice != nullptr && versionChoice->id != "whole" ? versionChoice->label : juce::String {};
    checkTabs.setTabs (std::move (tabs), vPage ? versionTab : group != nullptr ? group->checkId : juce::String {}, presentationContext);
    checkTabs.setVisible (false);
    std::vector<SelectionOption> choices;
    if (vPage) for (const auto& tab : versionTabs()) choices.push_back ({ tab.id, tab.label });
    else for (const auto& item : groups) choices.push_back ({ item.checkId, item.label });
    syncSelectionControl (checkChooser, choices, vPage ? versionTab : group != nullptr ? group->checkId : juce::String {});
    unavailable::set (checkChooser, ! choices.empty(), "Nothing to choose yet");
    checkChooser.setVisible ((page && ! groups.empty()) || (vPage && versionDetailsOpen));
    const bool chartEntry = chartMenuEntry();
    detailsButton.setButtonText (chartEntry ? i18n::tr ("Chart") : juce::String ("DETAILS"));
    detailsButton.getProperties().set ("opens_menu", chartEntry); // the button draws the menu arrow itself
    juce::String chartTitle = i18n::tr ("Chart");
    if (chartEntry && juce::isPositiveAndBelow (current.checkChartIndex, static_cast<int> (current.viewBindings.size())))
        chartTitle += ": " + compactChartName (current.viewBindings[static_cast<size_t> (current.checkChartIndex)]);
    if (compactChartOffset())
    {
        const auto shown = followOffsetText (current.followOffsetSeconds);
        chartTitle += i18n::tr (". Adjust offset here: %1").replace ("%1", shown);
        if (chartOffsetValue != nullptr) chartOffsetValue->setButtonText (shown);
    }
    detailsButton.setTitle (chartEntry ? chartTitle : juce::String ("Details"));
    detailsButton.setTooltip (chartEntry ? chartTitle : juce::String ("Show or hide details without changing the sound or comparison."));
    detailsButton.setVisible (page || vPage || compactCheck || chartEntry);
    detailsButton.setToggleState (vPage ? versionDetailsOpen : detailsOpen, juce::dontSendNotification);
    // V を鳴らしていなくても、WHOLE と同じ位置合わせの gain（同じ区間の音量差）で合わせて比べる（鳴らしていれば実際の
    // gain）。2026-10-04 まで V を鳴らさないと「音量未調整」で 4 帯域が「—」だった。
    const auto* timeline = current.visualTimeline.get();
    const auto sameSectionGain = current.bSelected && current.audibleComparisonSlot == 1 ? current.appliedGainDb
        : timeline != nullptr && timeline->binding.aligned && timeline->binding.matched ? timeline->binding.gainDb
        : std::numeric_limits<double>::quiet_NaN();
    juce::String versionPlays;
    using Stage = reference_audition::PendingAuditionView::Stage;
    if (vPage && timeline != nullptr && timeline->binding.aligned && sameSectionReady (timeline)
        && current.versionStep == SourceStep::ready
        && (current.pendingAudition.stage == Stage::none || current.pendingAudition.stage == Stage::play))
    {
        for (const auto& version : current.versions)
            if (version.id == current.versionId) { versionPlays = version.label; break; }
    }
    comparisonView.setSameSection (sameSection, sameSectionGain,
                                   versionChoice != nullptr ? versionChoice->views : std::vector<juce::String> {}, false,
                                   vPage && ! versionDetailsOpen, versionPlays, vPage && versionAuditionHeard (current));
    syncSelectionControl (checkSongBox, group != nullptr ? group->songs : std::vector<SelectionOption> {}, current.checkId);
    checkSongBox.setVisible (page && group != nullptr);
    const bool matching = current.comparisonMode == "loudness_match";
    matchButton.setVisible ((page || compact) && ! blindSession);
    unavailable::set (matchButton, matching, "This Check does not use loudness MATCH.");
    matchButton.setReady (matching && (current.bSelected ? current.audibleComparisonSlot == 2 : canHearCheck (current)));
    matchButton.setTooltip (! matching ? "This Check does not use loudness MATCH." : current.bSelected && current.audibleComparisonSlot == 2
        ? "Match C to the latest A over the Cue's length again, and keep it fixed."
        : "Play C matched to the latest A over the Cue's length.");
    const bool songAvailable = songSupported (current);  // 範囲の帯の Check は CUE のまま（押すと理由）
    const auto fullCue = SongSwitch::cueText (current.cueStartSeconds, current.cueEndSeconds, current.followA);
    songSwitch.setChoice (current.song.chosen, songAvailable,
                          compact || standardCheckChart() ? juce::String ("CUE") : fullCue, presentationContext,
                          standardCheckChart() ? fullCue : juce::String {});
    songSwitch.setVisible ((page || compact) && ! blindSession && group != nullptr && ! listeningCheck()
                           && (! compactCheck || detailsOpen));
    if (compactCheck) cueBox.setVisible (detailsOpen && current.cues.size() > 1);
    if (page)
    {
        // C の画面では V の選択と、Check と曲を 1 つにした選択欄を出さない（V の画面とタブ・曲で選ぶ）。
        versionBox.setVisible (false);
        checkBox.setVisible (false);
    }
    else if (compact)
        versionBox.setVisible (false);
    if (vPage)
    {
        // V の画面では C の CHECK SET・曲・Cue を出さない（C の画面で選ぶ。V の項目は決まっている）。
        presetBox.setVisible (false);
        checkBox.setVisible (false);
        cueBox.setVisible (false);
    }
}

void Component::layoutCheckPage (juce::Rectangle<int>& area, juce::Rectangle<int> selectors)
{
    const auto cSelectors = selectors;
    // 選択欄は A・B・C・V のボタンと同じ段（V：V / VERSION を全幅に。C：CHECK SET と C / SONG）。
    area.removeFromTop (panelGap());
    auto row = area.removeFromTop (checkTabsHeight());
    if (versionPage())
    {
        if (! detailedLayout())
        {
            // At compact sizes the selector occupies its own row, below the role buttons.
            row = area.removeFromTop (panelPickerHeight());
            detailsButton.setBounds (row.removeFromRight (78));
            row.removeFromRight (4);
            versionBox.setBounds (row);
            if (versionDetailsOpen)
            {
                auto detailRow = area.removeFromTop (panelPickerHeight());
                if (blindButton.isVisible())
                {
                    if (blindButton.getParentComponent() != this) addChildComponent (blindButton);
                    blindButton.setBounds (detailRow.removeFromRight (105));
                    detailRow.removeFromRight (4);
                }
                checkChooser.setBounds (detailRow);
            }
        }
        else
        {
            const auto controlHeight = presentationContext.density == observatory::Density::observatory ? 24 : 28;
            versionBox.setBounds (cSelectors.withSizeKeepingCentre (cSelectors.getWidth(), controlHeight));
            if (blindButton.isVisible())
            {
                if (blindButton.getParentComponent() != this) addChildComponent (blindButton);
                blindButton.setBounds (row.removeFromRight (120).withSizeKeepingCentre (120, 24));
                row.removeFromRight (6);
            }
            detailsButton.setBounds (row.removeFromRight (92));
            if (versionDetailsOpen) checkChooser.setBounds (row.removeFromLeft (juce::jmin (154, row.getWidth())));
        }
        return;
    }
    const bool standard = standardCheckChart();
    auto top = cSelectors.withSizeKeepingCentre (cSelectors.getWidth(), standard ? 24 : 28);
    const auto fieldRoom = juce::jmax (0, top.getWidth() - 12);
    auto setWidth = standard ? juce::jmin (70, fieldRoom / 3) : juce::jmin (230, fieldRoom / 2);
    auto viewWidth = standard ? juce::jmin (76, (fieldRoom - setWidth) / 2) : (fieldRoom - setWidth) / 2;
    if (! standard)
    {
        auto setNeed = selectorLookAndFeel.valueWidthWithChrome (presetBox);
        auto songNeed = selectorLookAndFeel.valueWidthWithChrome (checkSongBox);
        auto viewNeed = selectorLookAndFeel.valueWidthWithChrome (checkChooser);
        // The actual 1x Mac images lose about 8-10 ink pixels in every name against the
        // measured need (r6: set, r7: Japanese song, r8: view). Give all three names the same
        // allowance, up to 16 pixels each, for shaping, label insets and trailing space.
        const auto roomToSpare = fieldRoom - setNeed - songNeed - viewNeed;
        if (roomToSpare >= 0)
        {
            const auto inkAllowance = juce::jmin (16, roomToSpare / 3);
            setNeed += inkAllowance;
            songNeed += inkAllowance;
            viewNeed += inkAllowance;
            setWidth = juce::jlimit (setNeed, fieldRoom - songNeed - viewNeed, setWidth);
            viewWidth = juce::jlimit (viewNeed, fieldRoom - setWidth - songNeed, viewWidth);
        }
        else
        {
            // Not every name fits: the song comes first, the set and the view share what is left by need.
            const auto rest = fieldRoom - juce::jmin (songNeed + 4, fieldRoom * 46 / 100);
            setWidth = juce::jlimit (rest * 2 / 5, rest * 3 / 5, rest * setNeed / juce::jmax (1, setNeed + viewNeed));
            viewWidth = rest - setWidth;
        }
    }
    presetBox.setBounds (top.removeFromLeft (setWidth));
    top.removeFromLeft (6);
    checkChooser.setBounds (top.removeFromRight (viewWidth));
    top.removeFromRight (6);
    checkSongBox.setBounds (top);

    const auto match = row.removeFromRight (standard ? 58 : 74);
    matchButton.setBounds (match);
    row.removeFromRight (6);
    detailsButton.setBounds (row.removeFromRight (standard ? 68 : 92));
    row.removeFromRight (6);
    if (songSwitch.isVisible())
    {
        const auto text = standard ? juce::String ("CUE") : SongSwitch::cueText (current.cueStartSeconds, current.cueEndSeconds, current.followA);
        const auto width = SongSwitch::widthFor (text, presentationContext);
        songSwitch.setBounds (row.removeFromRight (width).withSizeKeepingCentre (width, SongSwitch::heightFor (presentationContext)));
        row.removeFromRight (6);
    }
    if (selectionVisible (cueBox) || cueBox.isVisible())
    {
        const auto wanted = juce::jmin (154, row.getWidth() / 3);
        const auto fits = row.getWidth() - playbackRowWidth() - 6;
        // Keep LOOP / FOLLOW A and the CUE/SONG switch on the control rail.
        // The optional Cue picker gets a separate row when its lane is squeezed.
        if (fits < juce::jmin (48, wanted))
            cueBox.setBounds (area.removeFromTop (panelPickerHeight()));
        else
        {
            cueBox.setBounds (row.removeFromLeft (juce::jmin (wanted, fits)));
            row.removeFromLeft (6);
        }
    }
    layoutPlayback (row);
}

// C と広い V の操作はそれぞれ一段。
int Component::checkTabsHeight() const
{
    if (versionPage() && ! detailedLayout()) return 0;
    if (! checkPage()) return versionSharedRail() ? 24 : versionPageRows;
    return 24;
}

// The Details timeline overlays C's chart above the bands and ticks, not the old control rail.
juce::Rectangle<int> Component::cueTimelineBounds() const noexcept
{
    if (! checkPage() || standardCheckChart() || ! detailsOpen || current.checks.empty()
        || ! std::isfinite (current.sourceDurationSeconds)) return {};
    return observationArea.withTrimmedBottom (48).removeFromBottom (checkFooterRow).reduced (6, 0);
}

bool Component::listeningCheck() const
{
    return current.listeningChecks.count (current.checkId.upToFirstOccurrenceOf ("/", false, false)) > 0;
}

// 2026-10-04（中身の伴わない表示を置かない）：耳で聴き比べる Check は Kirin OS も測っていない
// （「この項目は耳で聴き比べます」）。測っていない結果の箱（鳴らすと C−A がいつも 0.0）を出さず、案内だけ。
void Component::paintListeningPanel (juce::Graphics& g, juce::Rectangle<int> area) const
{
    surface_material::paintPanel (g, area.toFloat(), 0.72f);
    auto inner = area.reduced (detailedLayout() ? 12 : 3, detailedLayout() ? 8 : 1);
    g.setColour (COL_NORMAL);
    if (detailedLayout() && inner.getHeight() >= 48)
    {
        g.setFont (labelFont (presentationContext, typography::TextRole::metricLabel, typography::Composition::visualization));
        text_style::drawEllipsized (g, current.checkLabel, inner.removeFromTop (22), juce::Justification::centredLeft);
    }
    g.setFont (labelFont (presentationContext, typography::TextRole::status, typography::Composition::visualization));
    text_style::drawLines (g, listeningGuide ('C'), inner.reduced (detailedLayout() ? 24 : 0, 0), juce::Justification::centred, 3);
}

void Component::paintCheckPageLabels (juce::Graphics& g) const
{
    if (versionPage() && ! detailedLayout()) return;
    g.setColour (checkPage() ? COL_NORMAL : COL_TEXT_TERTIARY);
    g.setFont (labelFont (presentationContext, typography::TextRole::unit, typography::Composition::information));
    // 選択肢が 1 つの欄は読むだけの表示に替わる（selectionVisible）。そのときも見出しは出す。
    const auto above = [this, &g] (const juce::ComboBox& item, const juce::String& text)
    {
        if (item.isVisible() || selectionVisible (item))
            text_style::drawEllipsized (g, text, item.getBounds().withY (item.getY() - 17).withHeight (15),
                                        juce::Justification::centredLeft);
    };
    if (! detailedLayout()) above (presetBox, "CHECK SET");
    if (presetBox.isVisible() || selectionVisible (presetBox))
        help::note (detailedLayout() ? presetBox.getBounds()
                                     : presetBox.getBounds().withY (presetBox.getY() - 17).withHeight (15),
                    help_text::checkPurpose);
    if (! detailedLayout()) above (checkSongBox, "C / SONG");
}

int Component::checkFooterHeight() const noexcept
{
    if (listeningCheck() || current.viewBindings.empty()) return 0;
    const auto& shown = current.viewBindings[referencePrimaryViewIndex (current, presentationContext)];
    const bool bands = shown.startsWith ("spectrum_") && shown != "spectrum_full";
    return bands ? checkFooterRow + 4 : 0;
}

int Component::checkFooterHeightFor (juce::Rectangle<int> area) const noexcept
{
    const auto preferred = checkFooterHeight();
    if (! denseStatusCChart()) return preferred;
    const auto spare = area.getHeight() - 96 - 2 * main_frame::insetFor (presentationContext);
    return preferred > 0 && spare >= 18 ? juce::jmin (preferred, spare) : 0;
}

juce::Rectangle<int> Component::paintCheckFooter (juce::Graphics& g, juce::Rectangle<int> area) const
{
    if (! checkPage()) return area;
    if (const auto timeline = cueTimelineBounds(); ! timeline.isEmpty())
        paintCueBar (g, timeline, current, presentationContext);
    if (const auto height = checkFooterHeightFor (area); height > 0)
    {
        auto band = area.removeFromBottom (height);
        paintBandSummary (g, band.removeFromTop (juce::jmin (checkFooterRow, height)), current, presentationContext);
    }
    return area;
}
}
