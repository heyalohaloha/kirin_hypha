#include "../src/HostExecutableIdentity.h"
#include "TestTemporaryDirectory.h"
#include <cstdlib>
#include <iostream>
#include "../src/AtomicFile.h"
namespace
{
void require (bool ok, const char* what)
{
    if (ok) return;
    std::cerr << "Host identity: " << what << '\n';
    std::exit (EXIT_FAILURE);
}
}
#include "TestPathBudget.h"
int main (int argc, char** argv)
{
    // Read-only inspection uses the production reader on an installed host.
    if (argc == 3 && juce::String (argv[1]) == "--inspect")
    {
        const juce::File executable (juce::String::fromUTF8 (argv[2]));
        const auto identity = hypha::host_identity::read (executable);
        std::cout << "name=" << identity.name << " version=" << identity.version
                  << " fileVersion=" << identity.fileVersion
                  << " oldFileVersion=" << executable.getVersion() << '\n';
        return identity.version.isNotEmpty() ? EXIT_SUCCESS : EXIT_FAILURE;
    }
    const auto directory = hypha::tests::temporaryParent().getNonexistentChildFile ("host", {}, false);
    require (directory.createDirectory(), "create disposable fixture");
    struct Cleanup { juce::File path; ~Cleanup() { hypha::tests::removeFixtureDirectory (path); } } cleanup { directory };
    const auto absent = hypha::host_identity::read (directory.getChildFile ("absent"));
    require (absent.name.isEmpty() && absent.version.isEmpty(), "missing file fails closed");
    {
        using hypha::host_identity::offerFitsProcess;
        using Host = hypha::host_identity::MeasureIdentity;
        const Host reaper { "macOS 25G72", "arm64", "REAPER", "7.71" };
        require (offerFitsProcess (reaper, reaper), "an offer made in the DAW's own process");
        require (! offerFitsProcess (reaper, { "macOS 25G72", "arm64", "REAPER", "7.72" })
                 && ! offerFitsProcess (reaper, { "macOS 25G72", "arm64", "Live", "7.71" })
                 && ! offerFitsProcess (reaper, { "macOS 25G71", "arm64", "REAPER", "7.71" })
                 && ! offerFitsProcess (reaper, { "macOS 25G72", "x86_64", "REAPER", "7.71" })
                 && ! offerFitsProcess (reaper, {}), "each of the four facts still counts");
        // Logic 13 on Apple silicon: the offer says Logic, the process is macOS's Audio Unit helper.
        // Its bundle is an .xpc, so it has no version of its own (HostExecutableIdentity.cpp).
        const Host logic { "macOS 25G72", "arm64", "Logic Pro", "AUHostVersion 0x13018000" };
        for (const auto* helper : { "AUHostingServiceXPC_arrow", "AUHostingServiceXPC" })
        {
            require (offerFitsProcess (logic, { "macOS 25G72", "arm64", helper, {} })
                     && offerFitsProcess (logic, { "macOS 25G72", "arm64", helper, "1.0" }), "Logic through macOS's helper");
            require (! offerFitsProcess (logic, { "macOS 25G71", "arm64", helper, "1.0" })
                     && ! offerFitsProcess (logic, { "macOS 25G72", "x86_64", helper, "1.0" })
                     && ! offerFitsProcess (reaper, { "macOS 25G72", "arm64", helper, "7.71" })
                     && ! offerFitsProcess ({ "macOS 25G72", "arm64", "Logic Pro", "13.0.1" }, { "macOS 25G72", "arm64", helper, "1.0" })
                     && ! offerFitsProcess ({ "macOS 25G72", "arm64", helper, "1.0" }, { "macOS 25G72", "arm64", helper, "1.0" }),
                     "only a DAW that reported itself through the helper");
        }
        const Host inHelper { "macOS 25G72", "arm64", "AUHostingServiceXPC_arrow", {} };
        for (const auto* version : { "AUHostVersion 0x", "AUHostVersion 0x00000000", "AUHostVersion 0x1301800",
                                     "AUHostVersion 0x130180000", "AUHostVersion 0x1301800g", "0x13018000" })
            require (! offerFitsProcess ({ "macOS 25G72", "arm64", "Logic Pro", version }, inHelper), "a version nobody reported");
        require (! offerFitsProcess (logic, { "macOS 25G72", "arm64", "AUHostingCompatibilityService", {} })
                 && ! offerFitsProcess ({ "macOS 25G72", "arm64", "GarageBand", "AUHostVersion 0x13018000" }, inHelper),
                 "neither the compatibility service nor another DAW");
        require (! offerFitsProcess (logic, { "macOS 25G72", "arm64", "Logic Pro", "13.0.1" })
                 && ! offerFitsProcess ({ {}, "arm64", "Logic Pro", "13.0.1" }, { {}, "arm64", "Logic Pro", "13.0.1" }),
                 "a reported version is not the file's, and an unread fact fits nothing");
    }
   #if JUCE_MAC
    const auto app = directory.getChildFile ("Renamed Application.app");
    const auto executable = app.getChildFile ("Contents/MacOS/Studio Pro");
    require (executable.getParentDirectory().createDirectory(), "create macOS bundle layout");
    require (hypha::storage::writeText (executable, "fixture"), "create executable fixture");
    require (hypha::storage::writeText (app.getChildFile ("Contents/Info.plist"),
        "<?xml version=\"1.0\"?><plist version=\"1.0\"><dict>"
        "<key>CFBundleIdentifier</key><string>test.hypha.identity</string>"
        "<key>CFBundleExecutable</key><string>Studio Pro</string>"
        "<key>CFBundleShortVersionString</key><string>8.1.2 Build 113407</string>"
        "</dict></plist>"), "create native version metadata");
    require (executable.getVersion().isEmpty(), "old executable reader misses app version");
    const auto identity = hypha::host_identity::read (executable);
    require (identity.name == "Studio Pro" && identity.version == "8.1.2 Build 113407"
                 && identity.fileVersion == identity.version,
             "read containing bundle version without using its renamed folder name");
    const auto plain = directory.getChildFile ("Studio Pro");
    require (hypha::storage::writeText (plain, "fixture"), "create unbundled fixture");
    require (hypha::host_identity::read (plain).version.isEmpty(), "no unrelated bundle fallback");
    const auto unversioned = directory.getChildFile ("Unversioned.app/Contents/MacOS/Studio Pro");
    require (unversioned.getParentDirectory().createDirectory(), "create unversioned bundle");
    require (hypha::storage::writeText (unversioned, "fixture"), "create unversioned executable");
    require (hypha::host_identity::read (unversioned).version.isEmpty(),
             "missing bundle metadata cannot borrow a different app's identity");
    const auto write = [] (const juce::File& bundle, const char* version)
    {
        const auto host = bundle.getChildFile ("Contents/MacOS/host");
        require (host.getParentDirectory().createDirectory() && hypha::storage::writeText (host, "fixture"),
                 "create versioned host");
        require (hypha::storage::writeText (bundle.getChildFile ("Contents/Info.plist"),
            juce::String ("<?xml version=\"1.0\"?><plist version=\"1.0\"><dict>"
                "<key>CFBundleIdentifier</key><string>test.hypha.host</string>"
                "<key>CFBundleExecutable</key><string>host</string>"
                "<key>CFBundleShortVersionString</key><string>") + version
                + "</string><key>CFBundleVersion</key><string>" + version + "</string></dict></plist>"),
            "create versioned metadata");
        return host;
    };
    const auto daw = directory.getChildFile ("DAW.app");
    require (hypha::host_identity::measuredVersion (write (daw, "6.1.4")) == "6.1.4 / build 6.1.4",
             "a filled version is kept as written");
    require (hypha::host_identity::measuredVersion (write (daw.getChildFile ("Contents/MacOS/Helper.app"), "${version_name}"))
                 == "6.1.4 / build 6.1.4", "a helper with an unfilled version names the DAW around it");
    require (hypha::host_identity::measuredVersion (write (daw.getChildFile ("Contents/MacOS/Engine.app"), "2.0"))
                 == "2.0 / build 2.0", "a helper with its own version keeps it");
    require (hypha::host_identity::measuredVersion (write (directory.getChildFile ("Alone.app"), "${version_name}"))
                 == "${version_name} / build ${version_name}", "nothing is invented without an enclosing DAW");
   #elif JUCE_WINDOWS
    const auto executable = directory.getChildFile ("Studio Pro.exe");
    require (juce::File::getSpecialLocation (juce::File::hostApplicationPath).copyFileTo (executable),
             "copy resource-bearing fixture into disposable directory");
    require (executable.getVersion() == "8.1.2.0", "fixed WORD version reproduces missing build");
    const auto identity = hypha::host_identity::read (executable);
    require (identity.name == "Studio Pro" && identity.version == "8.1.2.113407"
                 && identity.fileVersion == "8.1.2.0",
             "read exact build from native FileVersion string resource");
    const auto plain = directory.getChildFile ("no-resource.exe");
    require (hypha::storage::writeText (plain, "fixture"), "create invalid version resource");
    require (hypha::host_identity::read (plain).version.isEmpty(), "no fixed-version fallback");
   #endif
    std::cout << "Host identity native boundary PASS\n";
}
