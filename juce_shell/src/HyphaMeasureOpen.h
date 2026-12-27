#pragma once

#include "HyphaMeasureLocalFile.h"
#include "HyphaFaultNotice.h"
#include "HyphaTextButton.h"
#include "HyphaUnavailableReason.h"
#include <array>
#include <functional>
#include <optional>
#include <juce_cryptography/juce_cryptography.h>
#include <utility>

namespace hypha::measure_open
{
class SavedResultNotice final : public juce::Component
{
public:
    inline static constexpr auto savedText = "Saved. Open the .hyphameasure file in Kirin OS";
    inline static constexpr auto savedAutoText = "Saved 2 files";
    inline static constexpr auto resultFileUse = ".hyphameasure: opens in Kirin OS";
    inline static constexpr auto tableFileUse = ".csv: opens in a spreadsheet";
    inline static constexpr auto sentText = "Request sent. Check the result in Kirin OS.";
    inline static constexpr auto previousSentText = "Request sent. Check the previous result in Kirin OS.";
    inline static constexpr auto nameTakenText
        = "Hypha doesn't replace files. Nothing was saved this time. Press Save result and use a new name.";
    inline static constexpr auto revealText = "Show saved file location";
    inline static constexpr auto openText = "Open in Kirin OS";
    inline static constexpr auto openingText = "Requesting Kirin OS";
    inline static constexpr auto openBasis = "Asks Kirin OS to open the original. Display is not confirmed here.";
    inline static constexpr auto previousOpenBasis = "Asks Kirin OS to open the previous copy without changing A/B. Readback is not confirmed here.";
    inline static constexpr auto fallbackText = "In Lens, go to Hypha and choose Open MEASURE result.";
    inline static constexpr auto launchFailedText = "Kirin OS open unconfirmed.";
    inline static constexpr auto largeFileText = "The saved result is larger than 16 MiB.";
    inline static constexpr auto largeFileNext = "Keep this file. Save a smaller result to a new file.";
    // Same size envelope as the current JSON writer and Kirin OS reader.
    // Local hand-off preflight, not a second schema validator.
    inline static constexpr juce::int64 maximumHandoffBytes = static_cast<juce::int64> (measure_file::maximumResultBytes);
    static constexpr bool isOverSize (juce::int64 size) noexcept { return size > maximumHandoffBytes; }
    inline static constexpr auto unavailableFileText = "The saved result is no longer here.";
    inline static constexpr auto emptyFileText = "The saved result is empty.";
    inline static constexpr auto unreadableFileText = "The saved result could not be read.";
    inline static constexpr auto changedFileText = "The file at the saved location has changed.";
    inline static constexpr auto emptyFileNext = "Save the result again to a new file.";
    inline static constexpr auto unavailableFileNext = u8"If you moved the file, choose it from Lens → Hypha. Otherwise, save the result again.";
    inline static constexpr auto savedJsonOnlyText = "JSON saved. CSV could not be saved.";
    inline static constexpr auto savedJsonOnlyActionText = "Saved .hyphameasure, not .csv. Press Save result to save both.";
    inline static constexpr auto previousJsonOnlyActionText = "JSON copy saved; no CSV. Copy with a new name.";
    inline static constexpr auto missingReceiptText = "Could not verify the save. Check the chosen folder before saving again.";
    static constexpr bool reportedSave (std::uint8_t result, bool automatic) noexcept
    {
        return result == KIRIN_MEASURE_FILE_WRITTEN || (automatic && result == KIRIN_MEASURE_FILE_JSON_ONLY);
    }

    explicit SavedResultNotice (bool historical = false) : previousCopy (historical)
    {
        openButton.setComponentID (previousCopy ? "previous-auto-open-in-kirin-os" : "measure-open-in-kirin-os");
        locationButton.setComponentID ("measure-saved-file-location");
        closeButton.setComponentID (previousCopy ? "previous-auto-close-copied-notice" : "measure-close-saved-notice");
        openButton.setColour (juce::TextButton::textColourOffId, COL_FLORA_BR);
        closeButton.setColour (juce::TextButton::textColourOffId, COL_NORMAL);
        openButton.onClick = [this]
        {
            if (state != State::saved || ! isVisible() || ! onOpen) return;
            const auto ticket = ++request;
            if (! file.existsAsFile() || file.isSymbolicLink()) { setState (State::fileUnavailable); return; }
            const auto size = file.getSize();
            if (isOverSize (size)) { setState (State::fileTooLarge); return; }
            if (size <= 0) { setState (State::fileEmpty); return; }
            const auto current = fingerprint (file, size);
            if (! current || ! savedContent) { setState (State::fileUnreadable); return; }
            if (*savedContent != *current)
            {
                setState (State::fileChanged);
                return;
            }
            setState (State::opening);
            onOpen (file, ticket);
        };
        // Only this explicit action reveals the verified local save, not a new
        // file, export, upload, or Kirin OS handoff. Keep the notice visible.
        locationButton.onClick = [this]
        {
            if (previousCopy || state != State::saved || ! isVisible() || ! mayReveal || ! mayReveal()) return;
            if (! file.existsAsFile() || file.isSymbolicLink()) { setState (State::fileUnavailable); return; }
            const auto size = file.getSize();
            if (isOverSize (size)) { setState (State::fileTooLarge); return; }
            if (size <= 0) { setState (State::fileEmpty); return; }
            const auto current = fingerprint (file, size);
            if (! current || ! savedContent) { setState (State::fileUnreadable); return; }
            if (*current != *savedContent) { setState (State::fileChanged); return; }
            if (mayReveal() && isVisible() && state == State::saved) file.revealToUser();
        };
        closeButton.onClick = [this] { clear(); };
        locationButton.setColour (juce::TextButton::textColourOffId, COL_FLORA_BR);
        locationButton.setMaximumLines (3);
        setFocusContainerType (FocusContainerType::keyboardFocusContainer);
        openButton.setWantsKeyboardFocus (true);
        openButton.setExplicitFocusOrder (1);
        closeButton.setWantsKeyboardFocus (true);
        locationButton.setWantsKeyboardFocus (true);
        locationButton.setExplicitFocusOrder (2);
        closeButton.setExplicitFocusOrder (3);
        addAndMakeVisible (openButton);
        addAndMakeVisible (closeButton);
        addChildComponent (locationButton);
    }

    bool showForWrite (std::uint8_t result, bool automatic, const juce::File& path,
                       const measure_file::WriteReceipt& receipt)
    {
        clear();
        const auto jsonOnly = automatic && result == KIRIN_MEASURE_FILE_JSON_ONLY;
        // The owned writer has already validated and installed the JSON.
        // Open that same original only; the companion is never a fallback.
        if (! reportedSave (result, automatic) || ! receipt.jsonDigest || receipt.publicationUncertain
            || ! path.hasFileExtension (measure_file::resultExtension)
            || (jsonOnly && (! path.existsAsFile() || path.isSymbolicLink())))
            return false;
        wasJsonOnly = jsonOnly;
        file = path;
        savedContent = receipt.jsonDigest; // never derive the saved baseline from a reopened path
        wasAuto = automatic;
        setState (State::saved);
        return true;
    }
    // A save that kept an existing file: the same plate, until Close.
    void showRefused()
    {
        clear();
        setState (State::refused);
    }
    // True only for acceptance of this particular local launch request;
    // neither an OS read receipt nor evidence of display on another device.
    bool complete (std::uint64_t ticket, bool accepted)
    {
        if (ticket != request || state != State::opening) return false;
        if (! accepted) { setState (State::failed); return false; }
        sent = true;
        setState (State::saved); // stays until Close, so the file and its folder can still be read
        return true;
    }
    void clear()
    {
        ++request;
        file = juce::File {};
        savedContent.reset();
        sent = false;
        if (state != State::hidden) setState (State::hidden);
    }
    // Buttons under the usual place (the open result list's): the notice then stands at the bottom.
    void keepClearOf (juce::Rectangle<int> buttons) { avoid = buttons; }
    void anchorWithin (juce::Rectangle<int> bounds)
    {
        const auto next = presentation::forEditor (juce::jmin (bounds.getWidth(), 600), bounds.getHeight());
        if (context != next)
        {
            context = next;
            openButton.setPresentationContext (context);
            closeButton.setPresentationContext (context);
            locationButton.setPresentationContext (context);
        }
        anchor = bounds.reduced (bounds.getHeight() < 300 ? 6 : 12);
        place();
    }
    fault::Id displayedFault() const noexcept
    {
        if (state == State::failed) return fault::Id::link;
        if (isFailure() && state != State::fileTooLarge) return fault::Id::read;
        return wasJsonOnly && (state == State::saved || state == State::opening) ? fault::Id::csv : fault::Id::none;
    }

    void paint (juce::Graphics& g) override
    {
        const auto box = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (kFieldFill);
        g.fillRoundedRectangle (box, 7.f);
        g.setColour (COL_FLORA.withAlpha (0.55f));
        g.drawRoundedRectangle (box, 7.f, 1.f);

        const auto rows = arrange (getWidth());
        g.setColour (COL_NORMAL);
        if (displayedFault() != fault::Id::none)
        {
            g.setFont (labelFont (context, typography::TextRole::legend));
            text_style::drawText (g, fault::copy (displayedFault()).code, rows.code, juce::Justification::centredRight);
        }
        g.setFont (labelFont (context, typography::TextRole::sectionTitle));
        text_style::drawLines (g, title(), rows.title, juce::Justification::centredLeft, 4);
        g.setFont (labelFont (context, typography::TextRole::body));
        for (int i = 0; i < rows.words.size(); ++i)
            text_style::drawLines (g, rows.words[i], rows.boxes[static_cast<std::size_t> (i)], juce::Justification::centredLeft, 4);
    }
    void resized() override
    {
        // Fonts are shared with nearby POST controls. The row can show both
        // labels at 300 px; the explanation wraps independently above it.
        const auto rows = arrange (getWidth());
        auto row = getLocalBounds().reduced (12, 10).removeFromBottom (27);
        if (locationButton.isVisible())
        {
            locationButton.setBounds (rows.location);
            locationButton.setTitle (locationButton.displayedText().replace ("\n", " "));
            locationButton.setDescription (file.getFullPathName());
        }
        closeButton.setBounds (row.removeFromRight (72));
        row.removeFromRight (8);
        openButton.setBounds (row.removeFromRight (juce::jmin (172, row.getWidth())));
        openButton.setTitle (openButton.displayedText());
        const bool mayOpen = state == State::saved || state == State::opening;
        const auto guidance = mayOpen ? text_style::shownText (previousCopy ? previousOpenBasis : openBasis) : juce::String {};
        openButton.setDescription (guidance);
        openButton.setTooltip (guidance);
        closeButton.setTitle (closeButton.displayedText());
    }

    std::function<void (const juce::File&, std::uint64_t)> onOpen;
    std::function<bool()> mayReveal;

private:
    const bool previousCopy;
    enum class State { hidden, saved, opening, refused, failed, fileUnavailable, fileEmpty, fileTooLarge, fileChanged, fileUnreadable };
    bool isFailure() const noexcept
    {
        return state == State::failed || state == State::fileUnavailable || state == State::fileEmpty
            || state == State::fileTooLarge || state == State::fileChanged || state == State::fileUnreadable;
    }
    // Called only on successful save notice or explicit open, never on the
    // audio thread. No open launch without the same bounded local content.
    static std::optional<juce::SHA256> fingerprint (const juce::File& candidate, juce::int64 size)
    {
        if (size <= 0 || isOverSize (size) || candidate.isSymbolicLink()) return {};
        auto stream = candidate.createInputStream();
        if (! stream || stream->getTotalLength() != size) return {};
        juce::SHA256 digest (*stream, size);
        if (stream->getPosition() != size || ! stream->getStatus().wasOk()
            || candidate.getSize() != size || candidate.isSymbolicLink()) return {};
        return digest;
    }
    juce::String title() const
    {
        if (state == State::refused) return nameTakenText;
        if (previousCopy) return wasJsonOnly ? previousJsonOnlyActionText : "Previous AUTO backup copied";
        return wasJsonOnly ? savedJsonOnlyActionText : wasAuto ? savedAutoText : savedText;
    }
    // The sentences under the title: what opens each file, the sent request, or why it cannot be opened.
    juce::StringArray sentences() const
    {
        juce::StringArray out;
        if (isFailure())
        {
            const bool empty = state == State::fileEmpty;
            const bool tooLarge = state == State::fileTooLarge;
            const bool changed = state == State::fileChanged;
            const bool unavailable = state == State::fileUnavailable;
            const bool unreadable = state == State::fileUnreadable;
            out.add (tooLarge ? largeFileText : empty ? emptyFileText : unavailable ? unavailableFileText
                     : unreadable ? unreadableFileText : changed ? changedFileText : launchFailedText);
            // This existing message contains a UTF-8 arrow. Decode before
            // reaching either lookup of the Japanese phrase or glyph shaping.
            out.add (juce::String::fromUTF8 (tooLarge ? largeFileNext : (empty || changed)
                ? emptyFileNext : (unavailable || unreadable) ? unavailableFileNext : fallbackText));
        }
        else if (sent && state == State::saved) out.add (previousCopy ? previousSentText : sentText);
        else if ((state == State::saved || state == State::opening) && wasAuto && ! wasJsonOnly && ! previousCopy)
        {
            out.add (resultFileUse);
            out.add (tableFileUse);
        }
        return out;
    }
    struct Rows
    {
        juce::Rectangle<int> title, location, code;
        juce::StringArray words;
        std::array<juce::Rectangle<int>, 2> boxes;
        int height = 0;
    };
    Rows arrange (int width) const
    {
        Rows rows;
        const auto inner = juce::jmax (1, width - 24);
        const auto tall = [this, inner] (const juce::String& words, typography::TextRole role)
        {
            const auto font = labelFont (context, role);
            return juce::jmax (18, juce::roundToInt (std::ceil (text_style::shownWrappedHeight (words, font, inner))) + 1);
        };
        int y = 10;
        rows.title = { 12, y, inner, tall (title(), typography::TextRole::sectionTitle) };
        y = rows.title.getBottom() + 2;
        rows.words = sentences();
        for (int i = 0; i < rows.words.size(); ++i)
        {
            rows.boxes[static_cast<std::size_t> (i)] = { 12, y, inner, tall (rows.words[i], typography::TextRole::body) };
            y += rows.boxes[static_cast<std::size_t> (i)].getHeight() + 2;
        }
        if (locationButton.isVisible())
        {
            rows.location = { 12, y + 2, inner, inner < 300 ? 52 : 38 }; // 狭い窓では file 名が 2 行になる
            y = rows.location.getBottom() + 2;
        }
        if (displayedFault() != fault::Id::none)
        {
            const auto label = fault::copy (displayedFault()).code;
            if (isFailure()) rows.code = { 12, y + 4, inner - 80, 27 };
            else
            {
                rows.code = { 12, y, inner, tall (label, typography::TextRole::legend) };
                y = rows.code.getBottom();
            }
        }
        rows.height = y + 4 + 27 + 10;
        return rows;
    }
    // Documents is named in the reader's language; another folder keeps its own name.
    juce::String locationWords() const
    {
        const auto folder = file.getParentDirectory();
        const auto named = folder == juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
            ? i18n::tr ("Documents") : folder.getFileName();
        const auto lead = i18n::tr ("Show in folder:");
        return lead + (lead.endsWithChar (':') ? " " : "") + named + " /\n" + file.getFileName();
    }
    void place()
    {
        if (anchor.isEmpty()) return;
        const auto width = juce::jmin (486, anchor.getWidth());
        // 上の段（タブと操作の行）に重ねる。下に置くと図の目盛・値・下の帯が知らせの裏になる。
        auto room = anchor.withSizeKeepingCentre (width, anchor.getHeight());
        const auto height = arrange (width).height;
        const auto top = room.withHeight (height);
        setBounds (top.intersects (avoid) ? room.removeFromBottom (height) : top);
    }
    void setState (State next)
    {
        state = next;
        setDescription (displayedFault() == fault::Id::none ? juce::String {} : fault::copy (displayedFault()).full());
        openButton.setButtonText (state == State::opening ? openingText : openText);
        hypha::unavailable::set (openButton, state == State::saved, state == State::opening ? openingText : "Save a result first.");
        openButton.setVisible (state == State::saved || state == State::opening);
        // No expiry while the same saved result/scope is shown. The editor
        // clears on explicit Close, changed scope, Blind, or loss of visibility.
        locationButton.setVisible (state == State::saved && ! previousCopy);
        locationButton.setButtonText (locationButton.isVisible() ? locationWords() : juce::String {});
        locationButton.setTooltip (locationButton.isVisible() ? text_style::shownText (revealText) : juce::String {});
        if (! locationButton.isVisible()) locationButton.setDescription ({});
        setVisible (state != State::hidden);
        place();
        resized();
        repaint();
    }
    State state = State::hidden;
    bool wasAuto = false, wasJsonOnly = false, sent = false;
    juce::File file;
    std::optional<juce::SHA256> savedContent;
    std::uint64_t request = 0;
    juce::Rectangle<int> anchor, avoid;
    presentation::Context context = presentation::defaultContext();
    hypha::HyphaTextButton openButton { openText }, closeButton { "Close" };
    hypha::HyphaTextButton locationButton { "", true, text_style::LabelPolicy::fixed };
};
}
