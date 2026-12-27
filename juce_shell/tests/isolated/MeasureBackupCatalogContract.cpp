#include "../../src/MeasureBackupCatalogPolicy.h"
#include <iostream>
#include <stdexcept>

using namespace hypha::measure_backup;
static void check (bool yes, const char* name)
{
    if (! yes) throw std::runtime_error (name);
    std::cout << name << '\n';
}
static std::string tag (std::string time, char id)
{
    return "auto-" + time + "-" + std::string (32, id);
}

int main()
{
    check (needsSnapshot ({ 1, 2, 1, Terminal::completed }, 0), "complete with a real result");
    check (needsSnapshot ({ 1, 2, 1, Terminal::interrupted }, 0), "confirmed interruption with a real result");
    check (! needsSnapshot ({ 1, 2, 0, Terminal::interrupted }, 0), "zero results are not recoverable");
    check (! needsSnapshot ({ 1, 2, 1, Terminal::none }, 0), "a transient missing status is not terminal");
    check (! needsSnapshot ({ 1, 0, 1, Terminal::completed }, 0), "no sealed file outside the existing writer");
    check (! needsSnapshot ({ 1, 2, 1, Terminal::completed }, 2), "a repeated display tick does not enqueue twice");
    check (canRecover (Receipt::both) && ! canRecover (Receipt::jsonOnly) && ! canRecover (Receipt::failed),
           "normal readback excludes incomplete writes");
    std::vector<Entry> candidates;
    const auto old = tag ("00000000000000000001", 'a');
    for (int i = 1; i <= 11; ++i)
    {
        auto time = std::to_string (i);
        candidates.push_back ({ tag (std::string (20 - time.size(), '0') + time, 'a'), true, true });
    }
    candidates.push_back ({ tag ("00000000100000000000", 'a'), true, false });
    candidates.push_back ({ "control", true, true });
    candidates.push_back ({ old, true, true }); // repeated enumeration isn't a record
    check (recoverable (candidates).size() == 11, "only complete app records are enumerated");
    check (pruneAfterSuccessfulWrite (candidates, Receipt::both) == std::vector<std::string>{ old },
           "the eleventh committed record displaces exactly the oldest");
    check (pruneAfterSuccessfulWrite (candidates, Receipt::jsonOnly).empty(), "failure does not prune retained results");
    check (ownTag (tag ("00000001798100000000", 'b')), "a contemporary wall-clock name fits the format");
    check (recoverable ({{ tag ("00000000000000000011", 'a'), true, true },
                        { tag ("00000000000000000011", 'b'), true, true }}).size() == 2,
           "two instances at the same time remain distinct");
    // The clock went back one hour: the backup made now is still the newest and is kept.
    std::vector<Entry> ten;
    for (int i = 0; i < 10; ++i)
        ten.push_back ({ tag ("0000000179810000000" + std::to_string (i), 'a'), true, true });
    check (nextTime (1798100000010ull, ten) == "00000001798100000010", "the clock's own time while it moves on");
    const auto afterRollback = nextTime (1798096400000ull, ten);
    check (afterRollback == "00000001798100000010", "a clock that went back continues from the newest name");
    ten.push_back ({ tag (afterRollback, 'b'), true, true });
    check (recoverable (ten).front() == tag (afterRollback, 'b')
               && pruneAfterSuccessfulWrite (ten, Receipt::both) == std::vector<std::string>{ tag ("00000001798100000000", 'a') },
           "the newest work is offered first and the oldest is removed");
    check (nextTime (5, { { "control", true, true }, { tag ("99999999999999999999", 'a'), true, true } })
               == "00000000000000000005", "foreign and exhausted names decide nothing");
    auto marked = ten;
    marked[2].saved = true;
    marked[10].held = true;
    marked[9].unowned = true;
    const auto offered = offerable (marked);
    check (offered.size() == 8 && std::find (offered.begin(), offered.end(), marked[2].tag) == offered.end()
               && std::find (offered.begin(), offered.end(), marked[10].tag) == offered.end()
               && std::find (offered.begin(), offered.end(), marked[9].tag) == offered.end(),
           "saved, live and unowned backups are not offered");
    check (pruneAfterSuccessfulWrite (marked, Receipt::both) == std::vector<std::string>{ marked[2].tag },
           "a saved copy is removed before an unsaved older one");
    marked[2].saved = false;
    marked[0].held = true;
    check (pruneAfterSuccessfulWrite (marked, Receipt::both) == std::vector<std::string>{ marked[1].tag },
           "a live instance's backup is never removed");
    std::cout << "19 independently asserted ordinary backup/retention predicates\n";
}
