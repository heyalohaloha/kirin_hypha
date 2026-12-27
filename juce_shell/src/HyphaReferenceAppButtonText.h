// Included in AppEntry's private section. Only display text and its ink boxes live here.
friend struct AppButtonTypographyAudit;

struct RailCaption
{
    juce::String name, second;
    juce::Rectangle<int> area, detail;
    bool warning = false, mayShortenName = false;

    bool operator== (const RailCaption& other) const noexcept
    {
        return name == other.name && second == other.second && area == other.area && detail == other.detail
            && warning == other.warning && mayShortenName == other.mayShortenName;
    }
};

// 名の字の大きさも、訳を下に描いた後の低い欄で決める（欄を決める所と描く所が同じ答えを使う）。
static bool showsLockedReason (juce::Rectangle<int> button) { return button.getHeight() >= 44 && button.getWidth() >= 120; }
static juce::Rectangle<int> lockedNameArea (juce::Rectangle<int> button, juce::Rectangle<int> name)
{ return showsLockedReason (button) ? name.withHeight (20).withY (button.getCentreY() - 18) : name; }

// 押せない訳を押す前に釦の中で言う。2 行が入る大きさだけ訳を下に描き、名の欄を上へ寄せて返す。
juce::Rectangle<int> paintLockedReason (juce::Graphics& g, juce::Rectangle<int> button, juce::Rectangle<int> name) const
{
    if (! showsLockedReason (button)) return name;
    const int y = button.getCentreY();
    line (g, i18n::tr ("Use in 2MIX"), { 24, y + 3, button.getWidth() - 48, 16 }, 13.f, COL_TEXT_SECONDARY, juce::Justification::centred);
    return lockedNameArea (button, name);
}

bool appHasSecondLine() const
{
    return showFirstMatchLabel();  // アプリを選ぶ前は「音量を合わせる」の一言を出さない
}

RailCaption rawRailCaption (int side) const
{
    const auto& button = side == 0 ? daw : side == 1 ? app : more;
    const auto local = button.getLocalBounds();
    if (side == 2)
    {
        const bool close = AppEndedNotice::offers (state);
        if (close) return { i18n::tr ("Close"), {}, local.reduced (3, 0), {} };
        const auto title = i18n::tr ("Compare menu");
        RailCaption result { title, {}, local.withTrimmedLeft (app_rail::menuLabelLeft)
                                              .withTrimmedRight (app_rail::menuLabelRight), {} };
        if (displayLanguage != i18n::Language::japanese)
        {
            result.name = title.upToFirstOccurrenceOf (" ", false, false);
            result.second = title.fromFirstOccurrenceOf (" ", false, false);
        }
        return result;
    }

    const bool locked = side == 1 && ! state.twoMix;
    const bool pick = side == 1 && ! locked && state.phase == Phase::idle;
    const bool pickWithHint = pick && button.isEnabled() && displayLanguage == i18n::Language::japanese;
    const bool failure = side == 1 && ! locked && state.phase == Phase::unavailable;
    const bool warning = failure && (state.reason == Reason::permission || state.reason == Reason::protectedAudio);
    const auto chosen = side == 1 ? selectedAppName() : juce::String();
    const auto name = side == 0 ? juce::String ("DAW") : failure
        ? juce::String (warning ? "!" : "APP") : pickWithHint ? juce::String ("APP")
        : pick ? i18n::tr (button.getWidth() >= 206 ? "APP   Choose an app" : "Choose APP")
        : chosen.isNotEmpty() ? chosen : juce::String ("APP");

    const bool full = button.getHeight() >= 32;
    const bool hasIcon = side == 1 && icon.isValid() && ! failure && ! locked;
    const bool needsSource = side == 1 && needsAppPlayback();
    const auto pos = full && button.getHeight() >= 48 ? 23.f : 16.f;
    const auto radius = full ? juce::jmin (13.f, (float (button.getHeight()) - 1.5f) * .23f) : 8.f;
    const int left = hasIcon || locked || needsSource || (side == 0 && needPlayback())
        ? int (pos + radius + 4.f) : pick ? 3 : 7;
    const int right = ! failure && ! locked && ! pick ? (pos > 20.f ? 24 : 20) : 3;
    RailCaption result { name, {}, local.withTrimmedLeft (left).withTrimmedRight (right), {}, warning,
                         side == 1 && ! failure && ! locked && ! pick && chosen.isNotEmpty() };
    if (locked) result.area = lockedNameArea (local, result.area);
    // 名前はいつも釦の真ん中。APP の一言は名前の下に残る場所がある高さだけで出し、下の枠から 5 px 離す。
    if (side == 1 && appHasSecondLine())
    {
        const int top = result.area.getCentreY() + app_rail::nameMaximum (getWidth(), button.getHeight()) / 2 + 1;
        const int room = local.getBottom() - 5 - top;
        if (room >= 15) result.detail = { local.getX() + 2, top, local.getWidth() - 4, room };
    }
    return result;
}

juce::Font railLabelFont (const juce::String& text, int pixels) const
{
    // Keep each language's existing face, but use exactly the height we measured.
    // The generic drawText path may reselect a JP face at its 11 px minimum.
    return labelFont (displayTextFont (text, presentationContext, typography::TextRole::body,
                                      typography::Composition::information), float (pixels));
}

bool railLineFits (const juce::String& text, int pixels, int width, int height) const
{
    if (text.isEmpty()) return true;
    if (width <= 0 || height < pixels) return false;
    const auto shown = text_style::shownText (text, text_style::LabelPolicy::fixed);
    return railLabelFont (shown, pixels).getStringWidthFloat (shown) <= float (width) - .5f;
}

void paintRailLine (juce::Graphics& g, const juce::String& text, juce::Rectangle<int> bounds,
                    int pixels, juce::Colour ink) const
{
    if (bounds.isEmpty() || text.isEmpty()) return;
    const auto shown = text_style::shownText (text, text_style::LabelPolicy::fixed);
    const auto font = railLabelFont (shown, pixels);
    const auto fitted = text_style::ellipsizedText (shown, font, float (bounds.getWidth()) - .5f);
    if (fitted.isEmpty()) return;
    g.setColour (ink);
    text_style::drawMeasured (g, fitted, bounds, font, juce::Justification::centred);
}

bool menuLineFits (const RailCaption& caption, int pixels) const
{
    if (more.getWidth() < 46) return false;
    const auto rows = app_rail::menuRows (more.getHeight(), pixels, caption.second.isEmpty() ? 1 : 2);
    return railLineFits (caption.name, pixels, caption.area.getWidth(), rows.height)
        && railLineFits (caption.second, pixels, caption.area.getWidth(), rows.height);
}

void refreshRailTypography (bool force = false)
{
    const std::array<RailCaption, 3> input { rawRailCaption (0), rawRailCaption (1), rawRailCaption (2) };
    // Audio progress can repaint this row often, but it only reshapes after the
    // visible title, language, font context or available width/height changes.
    if (! force && input == railInput) return;
    railInput = railText = input;
    const auto floor = app_rail::minimumForWidth (getWidth());
    auto& appFace = railText[1];
    if (appFace.mayShortenName && ! railLineFits (appFace.name, floor,
                                                 appFace.area.getWidth(), appFace.area.getHeight()))
        appFace.name = "APP"; // the existing narrow-name fallback, the full name stays accessible
    menuCaptionShown = menuLineFits (railText[2], floor);
    const auto namesFit = [&] (int pixels) {
        for (int side : { 0, 1 })
        {
            const auto& caption = railText[static_cast<std::size_t> (side)];
            if (! caption.warning && ! railLineFits (caption.name, pixels,
                                                     caption.area.getWidth(), caption.area.getHeight())) return false;
        }
        return true;
    };
    railFontHeight = app_rail::largestSharedHeight (getWidth(), [&] (int pixels) {
        return namesFit (pixels) && (! menuCaptionShown || menuLineFits (railText[2], pixels));
    });
    nameFontHeight = juce::jmax (railFontHeight, app_rail::nameMaximum (getWidth(), daw.getHeight()));
    while (nameFontHeight > railFontHeight && ! namesFit (nameFontHeight)) --nameFontHeight;
}

std::array<RailCaption, 3> railInput {}, railText {};
int railFontHeight = app_rail::minLabelHeight, nameFontHeight = app_rail::minLabelHeight;
bool menuCaptionShown = false;
