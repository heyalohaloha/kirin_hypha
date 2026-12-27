#include "ReferenceValidationStorageSandbox.h"
#include "ShortcutWindowsSpaceContractTest.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <iostream>
#include <stdexcept>

#if JUCE_MAC
void initialiseBlindProductHostApplication();
#endif
namespace hypha::tests
{
void verifyShortcutEditorActions();
void verifyShortcutTable();
void verifyShortcutKeys();
void verifyShortcutMarks();
void verifyQueuedAutomaticNotice();
#if ! KIRIN_HYPHA_PRE_DISPLAY
void verifyShortcutBlindScreenActions();
void verifyShortcutReferenceMoves();
#endif
}

int main (int argc, char** argv)
try
{
    if (argc == 2 && juce::String (argv[1]) == "windows-space-model")
    {
        hypha::tests::shortcut_windows_space_test::verify ([] (bool condition, const std::string& message)
        {
            if (! condition) throw std::runtime_error (message);
        });
        std::cout << "Windows Space synthetic routing model: PASS\n";
        return 0;
    }
    if (argc != 2 || (juce::String (argv[1]) != "actions" && juce::String (argv[1]) != "automatic-notice"
                      && juce::String (argv[1]) != "keys"))
        throw std::runtime_error ("Unknown shortcut test case");
    ReferenceValidationStorageSandbox sandbox;
    juce::ScopedJuceInitialiser_GUI initialise;
   #if JUCE_MAC
    initialiseBlindProductHostApplication();
   #endif
    if (juce::String (argv[1]) == "keys")
    {
        hypha::tests::verifyShortcutKeys();
        return 0;
    }
    hypha::tests::verifyQueuedAutomaticNotice();
    if (juce::String (argv[1]) == "automatic-notice") return 0;
    hypha::tests::verifyShortcutTable();
    hypha::tests::verifyShortcutEditorActions();
    hypha::tests::verifyShortcutKeys();
    hypha::tests::verifyShortcutMarks();
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    hypha::tests::verifyShortcutBlindScreenActions();
    hypha::tests::verifyShortcutReferenceMoves();
   #endif
    return 0;
}
catch (const std::exception& error)
{
    std::cerr << error.what() << '\n';
    return 1;
}
