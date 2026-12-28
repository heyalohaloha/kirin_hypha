// The user's one-time device-buffer confirmation for hosts without their own
// readback (stoppedall-2). Portable: no JUCE, DAW or audio device.
#include "signal/ConfirmedDeviceBuffer.h"
#include <cassert>
#include <cstring>
#include <iostream>
using namespace hypha::signal_product::confirmed_buffer;
namespace
{
constexpr Word at = 5000000000ull;
constexpr bool same (const Offered& a, const Offered& b) // std::array == is not constexpr in C++17
{ return a[0] == b[0] && a[1] == b[1] && a[2] == b[2] && a[3] == b[3]; }
Request side (bool post, Word prepare)
{
    Request r {};
    std::strcpy (r.project, post ? "post-project" : "pre-project");
    std::strcpy (r.instance, post ? "POST" : "PRE");
    std::strcpy (r.executable, "Cubase14");
    r.prepare = prepare; r.now = at; r.rate = 48000; r.pid = 4242;
    r.post = post ? 1 : 0; r.wrapper = 2; r.windows = 1;
    return r;
}
}
int main()
{
    static_assert (listed (512) && listed (441) && listed (4096) && ! listed (500) && ! listed (0) && ! listed (8192));
    static_assert (eligible (2, "Cubase14", true) && eligible (2, "Cubase 14", false) && eligible (2, "Cubase", false));
    static_assert (! eligible (2, "CubaseScanner", true) && ! eligible (2, "Cubase 014", true) && ! eligible (2, "Cubase ", true));
    static_assert (eligible (2, "Studio Pro", true) && eligible (2, "Studio One", false));
    static_assert (eligible (2, "Sonar", true) && eligible (2, "Cakewalk Sonar", true) && ! eligible (2, "Sonar", false));
    static_assert (eligible (2, "Ableton Live 12 Suite", true) && ! eligible (2, "Ableton Live 12 Suite ", true));
    static_assert (! eligible (2, "Live", true) && eligible (2, "Live", false) && ! eligible (2, "Ableton Live 12 Suite", false));
    static_assert (eligible (2, "BitwigPluginHost-ARM64-NEON", false) && eligible (2, "BitwigAudioEngine-X64-AVX2", true));
    static_assert (! eligible (2, "Bitwig Studio", false) && ! eligible (2, "BitwigPluginHost-", true));
    static_assert (eligible (3, "ProTools", true) && ! eligible (3, "Pro Tools", false) && ! eligible (3, "ProTools", false));
    // Hosts with their own readback never fall back to a confirmation.
    static_assert (! eligible (2, "REAPER", false) && ! eligible (2, "reaper", true));
    static_assert (! eligible (1, "Logic Pro", false) && ! eligible (1, "Live", false) && ! eligible (1, "REAPER", false));
    // Studio Pro's AU has no readback either (macOS only, the DAW's own process).
    static_assert (eligible (1, "Studio Pro", false) && eligible (1, "Studio One", false));
    static_assert (! eligible (1, "Studio Pro", true) && ! eligible (1, "Studio Pro Helper", false));
    // Every host that uses the book: no start before the choice, only in the
    // format it was made in, and a buffer, rate or preparation change ends it.
    struct Row { const char* name; std::uint8_t wrapper, otherWrapper, windows; };
    for (const Row row : { Row { "Studio Pro", 1, 2, 0 }, Row { "Studio Pro", 2, 1, 0 }, Row { "Studio Pro", 2, 3, 1 },
                           Row { "ProTools", 3, 2, 1 }, Row { "Live", 2, 1, 0 }, Row { "BitwigPluginHost-ARM64-NEON", 2, 1, 0 } })
    {
        const auto of = [&row] (bool isPost, Word prepare)
        {
            auto r = side (isPost, prepare);
            std::strcpy (r.executable, row.name);
            r.wrapper = row.wrapper; r.windows = row.windows;
            return r;
        };
        Book chosen;
        Word post {}, pre {};
        assert (! chosen.read (of (true, 11), post) && post == 0 && ! chosen.read (of (false, 22), pre) && pre == 0);
        auto press = of (true, 11);
        press.frames = 256;
        assert (chosen.confirm (press) && chosen.read (of (true, 11), post) == 256
                && chosen.read (of (false, 22), pre) == 256 && pre == post && pre != 0);
        auto wrongFormat = of (true, 11);
        wrongFormat.wrapper = row.otherWrapper;
        Word other {};
        assert (! chosen.read (wrongFormat, other) && other == 0);
        const auto before = post;
        assert (chosen.confirm (press)); // the format change above may have ended it
        press.frames = 512;              // another buffer: a new identity, so a running pair ends
        assert (chosen.confirm (press) && chosen.read (of (true, 11), post) == 512 && post != before);
        auto rate = of (true, 11);
        rate.rate = 44100;
        assert (! chosen.read (rate, other) && ! chosen.current());
        assert (chosen.confirm (press) && chosen.read (of (false, 22), pre) == 512);
        assert (! chosen.read (of (false, 23), pre) && pre == 0 && ! chosen.current());
    }

    Book book;
    Word a {}, b {};
    auto post = side (true, 11), pre = side (false, 22);
    assert (! book.read (post, a) && a == 0); // nothing confirmed
    auto press = post;
    press.frames = 500;
    assert (! book.confirm (press)); // not a listed size
    auto prePress = pre;
    prePress.frames = 512;
    assert (! book.confirm (prePress)); // only POST's explicit menu choice confirms
    press.frames = 512;
    assert (book.confirm (press) && book.current() && book.confirmedFrames() == 512);
    assert (book.read (post, a) == 512 && a != 0);
    pre.now = at + 1000000000ull; // PRE joins inside the window with its own preparation
    assert (book.read (pre, b) == 512 && b == a);
    assert (book.read (pre, b) == 512 && book.read (post, a) == 512 && a == b);
    auto reprepared = pre;
    reprepared.prepare = 23; // the host re-prepared PRE: both sides must confirm again
    assert (! book.read (reprepared, b) && b == 0 && ! book.current());
    assert (! book.read (post, a) && a == 0);

    Word seen {1};
    assert (! book.peek (seen) && seen == 0); // withdrawn: an answer, not "unreadable"
    assert (book.confirm (press) && book.peek (seen) == 512);
    const auto first = seen;
    assert (book.confirm (press) && book.peek (seen) == 512 && seen != first); // confirmed again
    Word joined {};
    assert (book.read (post, joined) == 512 && joined == seen);
    Word c {};
    assert (book.read (post, c) == 512 && c != 0 && c != b); // a new confirmation is a new identity
    auto late = pre;
    late.now = at + Book::joinWindowNs + 1; // a side that never read in the window
    assert (! book.read (late, b) && book.current());
    auto other = post;
    other.pid = 999; // another process cannot use this book's confirmation
    assert (! book.read (other, b) && book.current());
    auto foreignRate = other;
    foreignRate.rate = 44100; // rate belongs to the foreign process, not owner
    assert (! book.read (foreignRate, b) && b == 0 && book.current());
    auto foreignWrapper = other;
    std::strcpy (foreignWrapper.executable, "ProTools");
    foreignWrapper.wrapper = 3;
    assert (! book.read (foreignWrapper, b) && b == 0 && book.current());
    assert (book.read (post, a) == 512 && a == c);
    auto reaper = post;
    std::strcpy (reaper.executable, "REAPER");
    assert (! book.read (reaper, b) && book.current());
    auto rate = post;
    rate.rate = 44100; // a new rate is a new preparation
    assert (! book.read (rate, b) && ! book.current());

    assert (book.confirm (press));
    auto blank = pre;
    std::memset (blank.instance, 0, sizeof (blank.instance));
    assert (! book.read (blank, b) && book.current());
    auto stale = post;
    stale.prepare = 0;
    assert (! book.read (stale, b));
    book.withdraw();
    assert (! book.current() && ! book.read (post, b) && book.confirmedFrames() == 0);
    // The Book stores the user's explicit device value; it cannot report the
    // independently observed native callback frame count or the actual setting.
    auto nextChoice = press;
    nextChoice.frames = 256;
    assert (book.confirm (nextChoice));
    assert (book.read (post, a) == 256);
    assert (book.read (pre, b) == 256 && a == b);
    assert (a != c); // changing a valid configured value creates a different bound choice
    book.withdraw();
    assert (! book.current());
    // A device whose size is outside the list (Studio Pro, Realtek: 528).
    static_assert (same (arriving (528), { 528, 1056, 2112, 264, 132 }) && same (arriving (264), { 264, 528, 1056, 132, 66 }));
    static_assert (same (arriving (0), {}) && same (arriving (256), {}) && same (arriving (8), { 16 }));
    static_assert (same (arriving (1200), { 1200, 2400, 600, 300 }) && same (arriving (0xffffffffu), {}));
    static_assert (accepts (arriving (528), 528) && accepts (arriving (528), 512) && ! accepts (arriving (528), 500));
    static_assert (! accepts (Offered {}, 528) && ! accepts (Offered {}, 0) && ! accepts (Offered { 8192, 8 }, 8192));
    auto odd = press;
    odd.frames = 528;
    assert (! book.confirm (odd)); // not shown: the arriving size is still unknown (delivered 0)
    odd.offered = arriving (528);
    odd.frames = 500;
    assert (! book.confirm (odd) && ! book.current()); // neither listed nor shown
    odd.frames = 528;
    assert (book.confirm (odd) && book.read (post, a) == 528 && book.read (pre, b) == 528 && a == b);
    assert (! book.read (reprepared, b) && ! book.current()); // a new preparation ends it
    // The IDs stand for what the menu showed, whatever arrives after it opened.
    // Dropout protection: a 528 device processed in 1056 or 2112 still shows 528.
    static_assert (same (arriving (1056), { 1056, 2112, 528, 264 }) && same (arriving (2112), { 2112, 1056, 528 }));
    static_assert (accepts (arriving (1056), 528) && accepts (arriving (2112), 528) && same (arriving (529), { 529, 1058, 2116 }));
    constexpr auto shown = arriving (528);
    static_assert (menuChoice (choices.size() + 1, shown, 0) == 528 && menuChoice (choices.size() + 2, shown, 0) == 1056);
    static_assert (menuChoice (choices.size() + 5, shown, 0) == 132 && menuChoice (choices.size() + 6, shown, 0) == 0 && menuChoice (choices.size() + 7, shown, 0) == 0);
    static_assert (menuChoice (choices.size(), shown, 441) == 441 && menuChoice (9, shown, 0) == 512);
    std::cout << "confirmed device buffer: listed sizes, eligible hosts, PRE join, re-prepare, rate, withdraw PASS\n";
    return 0;
}
