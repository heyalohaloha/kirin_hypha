// Why a partial AUTO list stopped: every cause has its own place in the words,
// the first cause of a run wins, and the sentence names the button on screen.
#include "measure/AutoEndCopy.h"
#include "measure/AutoResultHeading.h"
#include "signal/ProductSignalTypes.h"
#include <cassert>
#include <cstring>
#include <set>

int main()
{
    using namespace hypha::measure_face;
    using hypha::signal_product::wait_cause::Book;
    using hypha::signal_product::wait_cause::Cause;
    using hypha::signal_product::wait_cause::word;

    std::set<std::string> names;
    for (int n = 1; n <= static_cast<int> (Cause::tooManyMuted); ++n)
    {
        const auto cause = static_cast<Cause> (n);
        assert (names.insert (word (cause)).second); // its own name in the file
        const auto kind = autoEndKind (cause);
        for (const bool japanese : { false, true })
        {
            const auto reason = autoEndReason (kind, japanese);
            assert (reason.isEmpty() == (cause == Cause::userStop));
            // The next step names the button with whatever words it shows now.
            for (const juce::String button : { juce::String ("Resume"), juce::String::fromUTF8 ("続きから測定"),
                                               juce::String::fromUTF8 ("確認 -60 dBFS") })
            {
                const auto next = autoEndNextStep (kind, japanese, button, true, {}, false);
                assert (next.isEmpty() == (cause == Cause::userStop));
                const auto open = japanese ? juce::String::fromUTF8 ("「") : juce::String ("\"");
                const auto close = japanese ? juce::String::fromUTF8 ("」") : juce::String ("\"");
                if (next.isNotEmpty())
                    assert (button.contains (next.fromFirstOccurrenceOf (open, false, false)
                                                 .upToFirstOccurrenceOf (close, false, false)));
            }
        }
    }
    assert (autoEndReason (autoEndKind (Cause::none), true).contains (juce::String::fromUTF8 ("原因を特定できませんでした")));
    assert (autoEndKind (Cause::takeLimit) == AutoEndKind::unfinished);
    assert (autoEndKind (Cause::evidenceStale) == AutoEndKind::screenStall);
    assert (autoEndReason (AutoEndKind::preSide, true).startsWith ("PRE"));
    assert (autoEndKind (Cause::ownerExpired) != AutoEndKind::setup);
    assert (autoEndKind (Cause::ownerExpired) != autoEndKind (Cause::detached));
    assert (autoEndKind (Cause::pairChanged) != autoEndKind (Cause::formatChange));
    assert (autoEndKind (Cause::stateRestored) != autoEndKind (Cause::planChanged));
    assert (autoEndKind (Cause::noAudioPath) != autoEndKind (Cause::hostChanged));
    assert (!autoEndReason (autoEndKind (Cause::ownerExpired), false).containsIgnoreCase ("setup"));
    assert (autoEndReason (autoEndKind (Cause::ownerExpired), true).contains (juce::String::fromUTF8 ("状態の更新が10秒止まった")));
    assert (!autoEndReason (autoEndKind (Cause::hostChanged), true).contains (juce::String::fromUTF8 ("設定が変わった")));

    // What the DAW or the chain did is said as itself, with what to do about it.
    assert (autoEndReason (autoEndKind (Cause::preWithheld), true).contains (juce::String::fromUTF8 ("PREが試験の音を停止しました")));
    assert (autoEndReason (autoEndKind (Cause::captureLost), true).contains (juce::String::fromUTF8 ("読み取りが途切れた")));
    assert (autoEndReason (autoEndKind (Cause::captureInvalid), true) == autoEndReason (autoEndKind (Cause::captureLost), true));

    // What the return showed is said as itself; only "not confirmed" keeps the common words.
    assert (autoEndReason (autoEndKind (Cause::delayChanged), true)
                == juce::String::fromUTF8 ("プラグインの遅延が途中で変わったため、測定を停止しました。"));
    assert (autoEndReason (autoEndKind (Cause::delayChanged), false)
                == "The plug-in's delay changed during the measurement, so it stopped.");
    assert (autoEndReason (autoEndKind (Cause::returnTooLoud), true).contains (juce::String::fromUTF8 ("20 dB以上大きい")));
    assert (autoEndReason (autoEndKind (Cause::signalNotReturned), true).contains (juce::String::fromUTF8 ("正しく受け取れず")));
    for (const auto cause : { Cause::delayChanged, Cause::returnTooLoud })
        assert (autoEndNextStep (autoEndKind (cause), true, "X", true, {}, false)
                    == autoEndNextStep (AutoEndKind::signal, true, "X", true, {}, false));

    // Nobody pressed within 3 minutes: not a failure, and the next step is the usual button.
    {
        const auto kind = autoEndKind (Cause::bodyExpired);
        const auto button = juce::String::fromUTF8 ("確認 -60 dBFS");
        assert (kind == AutoEndKind::waitExpired);
        assert (autoEndReason (kind, true) == juce::String::fromUTF8 ("3分たったので、確認を最初からにします。"));
        assert (autoEndReason (kind, false) == "3 minutes passed, so the checks start over.");
        assert (! autoEndReason (kind, true).contains (juce::String::fromUTF8 ("停止")));
        assert (autoEndNextStep (kind, true, button, true, {}, false)
                    == juce::String::fromUTF8 ("「確認 -60 dBFS」を押します。"));
        // A press that did not start in time keeps its own words.
        assert (autoEndKind (Cause::startExpired) == AutoEndKind::timing);

        // The words stay until the next press, then they are gone.
        AutoSnapshot list;
        list.ended = true;
        list.endCause = static_cast<std::uint8_t> (Cause::bodyExpired);
        assert (list.endedOnItsOwn());
        list.forgetEnd();
        assert (! list.endedOnItsOwn() && list.endCause == 0);
    }
    for (const bool held : { false, true })
        assert (autoEndNextStep (autoEndKind (Cause::chainSounds), true, "X", true, {}, held)
                    .contains (juce::String::fromUTF8 ("NOISE・ANALOGや長い残響を切")));

    // Every place is taken: the way out is said first, whether Start can be pressed or not.
    for (const bool japanese : { false, true })
        for (const auto& [ready, held] : { std::pair (false, false), std::pair (false, true), std::pair (true, true) })
            assert (autoEndNextStep (autoEndKind (Cause::tooManyMuted), japanese, "X", ready, "why", held)
                        .contains (japanese ? juce::String::fromUTF8 ("新しいPOSTを1つ挿し") : juce::String ("Insert one new POST")));

    Book book;
    book.note (7, Cause::none);
    assert (book.find (7) == Cause::none);
    book.note (7, Cause::evidenceStale, 2003);
    book.note (7, Cause::userStop, 9);
    assert (book.find (7) == Cause::evidenceStale); // the first reason stays
    assert (book.lateMs (7) == 2003);
    book.note (7 + 32, Cause::takeLimit);           // a later run takes the slot
    assert (book.find (7) == Cause::none && book.find (7 + 32) == Cause::takeLimit);
    assert (book.lateMs (7) == 0 && book.lateMs (7 + 32) == 0);
    constexpr std::uint64_t wide = 0x123456789abcULL; // more than 40 bits of run id
    book.note (wide, Cause::preWithheld, 70000);
    assert (book.find (wide) == Cause::preWithheld && book.lateMs (wide) == 0xffff);

    // Held POST is not "no resume".
    assert (std::strcmp (autoInterruptedSaveCopy (AutoHeading::interrupted, true, false, true),
                         "Return the output to continue from here.") == 0);
    assert (std::strcmp (autoInterruptedSaveCopy (AutoHeading::interrupted, true, false, false),
                         "Save points; no resume.") == 0);
    // A restarted audio path is said as a possibility, never as a fact or a setting.
    for (const auto cause : { Cause::hostChanged, Cause::released })
    {
        assert (autoEndKind (cause) == AutoEndKind::audioRestarted);
        assert (autoEndReason (autoEndKind (cause), true).contains (juce::String::fromUTF8 ("可能性")));
        assert (autoEndReason (autoEndKind (cause), false).contains ("may have"));
        assert (autoEndNextStep (autoEndKind (cause), true, juce::String::fromUTF8 ("続きから測定"), true, {}, false)
                    == juce::String::fromUTF8 ("「続きから測定」を押します。"));
    }
    // PRE speaks first; POST's own reason for the same run is what the screen says.
    {
        Book book;
        book.note (7, Cause::preSide, 23);
        book.refinePreSide (7, Cause::hostChanged);
        book.note (7, Cause::hostChanged);
        assert (book.find (7) == Cause::hostChanged && book.lateMs (7) == 23);
        assert (! autoEndReason (autoEndKind (book.find (7)), true).startsWith ("PRE"));
        book.refinePreSide (7, Cause::released); // only "pre_side" is ever replaced
        assert (book.find (7) == Cause::hostChanged);

        book.note (8, Cause::preSide);
        book.refinePreSide (9, Cause::hostChanged);      // another run
        book.refinePreSide (8 + 32, Cause::hostChanged); // another run in the same place
        assert (book.find (8) == Cause::preSide && book.find (9) == Cause::none && book.find (40) == Cause::none);
        for (const auto weak : { Cause::none, Cause::passiveUnstable, Cause::requestChanged, Cause::userStop,
                                 Cause::modeChanged, Cause::planChanged, Cause::pairChanged, Cause::detached })
            book.refinePreSide (8, weak);
        assert (book.find (8) == Cause::preSide);

        book.note (10, Cause::userStop);
        book.refinePreSide (10, Cause::hostChanged);
        assert (book.find (10) == Cause::userStop);
        book.refinePreSide (0, Cause::hostChanged);
        assert (book.find (0) == Cause::none);
    }
    return 0;
}
