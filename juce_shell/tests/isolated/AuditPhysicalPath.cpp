#include "../TestAuditPhysicalPath.h"
#include <cassert>
#include <cstdlib>
#include <filesystem>
#include <iostream>
namespace fs = std::filesystem;
int main (int argc, char** argv)
{
    assert (argc == 2);
    const auto base = fs::canonical (fs::u8path (argv[1]));
    const auto alias = base / "alias";
    const auto physical = base / "physical";
    const auto outside = base / "outside";
    assert (fs::create_directory (physical));
    assert (fs::create_directory (outside));
    std::error_code ec;
    fs::create_directory_symlink (physical, alias, ec);
    if (! ec)
    {
        auto entry = hypha::tests::auditEntryWithPhysicalParent(alias / "saved");
        assert (entry.lexically_relative(physical).generic_u8string() == "saved");
    }
    else std::cout << "directory alias fixture unavailable on this test host\n";
    assert (hypha::tests::auditEntryWithPhysicalParent(outside/"saved").lexically_relative(physical).generic_u8string() == "../outside/saved");
    assert (hypha::tests::auditEntryWithPhysicalParent(alias) == alias); // never follows final symlink
    assert (hypha::tests::auditEntryWithPhysicalParent(physical/"saved") == physical/"saved");
    bool missing = false;
    try { (void) hypha::tests::auditEntryWithPhysicalParent(base/"absent"/"saved"); }
    catch (const fs::filesystem_error&) { missing = true; }
    assert (missing);
    // The storage guard reads every folder of a checkout and refuses directory links in it.
    fs::remove (alias, ec);
    assert (! fs::exists (fs::symlink_status (alias)));
}
