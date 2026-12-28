#pragma once

#include "../src/AtomicFile.h"
#include "../src/HyphaKirinPopupMenu.h"
#include "../src/HyphaMeterMaterialMenu.h"
#include "../src/HyphaMeterMaterialPreference.h"
#include "../src/HyphaObservatoryView.h"
#include "../src/HyphaUiPreferences.h"
#include "TestTemporaryDirectory.h"
#include "TestPathBudget.h"
#include <stdexcept>

namespace hypha::tests
{
inline void verifyMeterMaterialPreferenceContract()
{
    using meter_material::Material;
    const auto require = [] (bool ok, const char* why)
    {
        if (! ok) throw std::runtime_error (why);
    };
    const auto directory = temporaryParent().getNonexistentChildFile (
        juce::String::fromUTF8 (u8"計器の設定"), {}, false);
    require (directory.createDirectory().wasOk(), "create a synthetic Unicode preference directory");
    const auto file = directory.getChildFile ("ui-preferences.txt");
    MeterMaterialPreference first (file), second (file);
    require (first.materialAt (0u) == Material::glass
          && second.materialAt (0u) == Material::glass, "absent is glass in both windows");
    require (storage::writeText (file, "corrupted\nmeter_material=ivory\n"), "seed corrupt fixture");
    require (first.materialAt (900u) == Material::glass, "invalid header stays glass");
    const auto oldPreference = juce::String ("KIRIN_OTHER_UI_PREFERENCES_V1\nother_setting=preserve\n");
    const auto unusedFormat = directory.getChildFile ("other-preferences.txt");
    // writeText defaults to CRLF; the comparison below is of exact bytes, so seed with LF.
    require (storage::writeText (unusedFormat, oldPreference, false, false, "\n"), "seed a different preferences format");
    require (ui_preferences::read (unusedFormat, "other_setting").isEmpty()
          && ! ui_preferences::write (unusedFormat, "language", "ja")
          && unusedFormat.loadFileAsString() == oldPreference, "unsupported preference format is not silently replaced");
    const auto tooManySettings = juce::String ("KIRIN_HYPHA_UI_PREFERENCES_V1\nother_setting=")
        + juce::String::repeatedString ("a", 16'384) + "\n";
    require (storage::writeText (unusedFormat, tooManySettings, false, false, "\n"), "seed ordinary text beyond the preference size policy");
    const auto keptAside = [&] (const juce::File& of, const juce::String& bytes) {
        const auto found = directory.findChildFiles (juce::File::findFiles, false, of.getFileName() + ".broken-*");
        const bool kept = found.size() == 1 && found[0].loadFileAsString() == bytes;
        for (const auto& aside : found) aside.deleteFile();
        return kept;
    };
    require (ui_preferences::read (unusedFormat, "other_setting").isEmpty()
          && ui_preferences::write (unusedFormat, "language", "ja")
          && ui_preferences::read (unusedFormat, "language") == "ja"
          && keptAside (unusedFormat, tooManySettings), "an oversized file is kept aside, not overwritten");
    for (const auto& damaged : { juce::String(), juce::String ("garbage\nlanguage=en\n") })
    {
        require (storage::writeText (unusedFormat, damaged, false, false, "\n"), "seed a damaged preference file");
        require (ui_preferences::write (unusedFormat, "language", "ja")
              && ui_preferences::read (unusedFormat, "language") == "ja"
              && keptAside (unusedFormat, damaged), "a damaged file is kept aside and settings save again");
    }
    const auto newPreference = directory.getChildFile ("new-preferences.txt");
    require (ui_preferences::write (newPreference, "language", "ja")
          && ui_preferences::read (newPreference, "language") == "ja", "first normal save still works");
    require (storage::writeText (file,
        "KIRIN_HYPHA_UI_PREFERENCES_V1\nunknown=unchanged\nshow_hover_help=0\nmeter_material=future\nlanguage=ja\n"),
        "seed all keys out of order");
    require (second.materialAt (900u) == Material::glass, "unknown valid-header value is glass");
    require (first.setMaterialAt (Material::ivory, 950u) && first.materialAt (950u) == Material::ivory,
             "explicit change is immediate in the same session");
    require (second.materialAt (1799u) == Material::glass
          && second.materialAt (1800u) == Material::ivory,
             "independent preference refreshes the same key within one second");
    require (ui_preferences::read (file, "show_hover_help") == "0"
          && ui_preferences::read (file, "language") == "ja"
          && ui_preferences::read (file, "unknown") == "unchanged",
             "all other preference keys are left alone");
    require (second.setMaterialAt (Material::glass, 1850u)
          && first.materialAt (1850u) == Material::glass, "window changes work in both directions");

    const auto blocker = directory.getChildFile ("not-a-directory");
    require (storage::writeText (blocker, "fixture"), "block only temporary preference path");
    MeterMaterialPreference fallback (blocker.getChildFile ("ui-preferences.txt"));
    require (! fallback.setMaterialAt (Material::ivory, 0u)
          && fallback.materialAt (9000u) == Material::ivory
          && ! blocker.getChildFile ("ui-preferences.txt").exists(),
             "unwritable path keeps the local session choice, without saved state");
    MeterMaterialPreference recreated (blocker.getChildFile ("ui-preferences.txt"));
    require (recreated.materialAt (0u) == Material::glass, "failed setting is not retained on recreation");
    require (removeFixtureDirectory (directory), "remove only the owned fixture directory");

    const auto checkTexts = [&] (const char* english, const char* japanese)
    {
        const auto label = juce::String (english);
        using i18n::Language;
        require (i18n::translate (label, Language::english) == label
              && i18n::translate (label, Language::japanese) == juce::String::fromUTF8 (japanese),
                 "finish menu uses exact English and Japanese copy");
        for (const auto language : { Language::english, Language::japanese })
        {
            const i18n::ScopedLanguage scoped (language);
            int width = 0, height = 0;
            kirin_popup::appearance().getIdealPopupMenuItemSize (
                label, false, ui_contract::pairMenuItemHeight, width, height);
            require (width > 0 && width <= 300 && height >= ui_contract::pairMenuItemHeight,
                     "translated menu fits in the smallest menu width");
        }
    };

    for (const auto material : { Material::glass, Material::ivory })
    {
        juce::PopupMenu menu;
        meter_material::addMenu (menu, material);
        juce::PopupMenu::MenuItemIterator parent (menu);
        require (parent.next() && parent.getItem().text == "Meter finish"
              && parent.getItem().subMenu != nullptr, "one real submenu under Display");
        checkTexts ("Meter finish", u8"計器の外観");
        juce::PopupMenu::MenuItemIterator child (*parent.getItem().subMenu);
        require (child.next() && child.getItem().text == "Glass (Hypha)"
              && child.getItem().isTicked == (material == Material::glass)
              && meter_material::menuChoice (child.getItem().itemID) == Material::glass, "glass choice and tick");
        require (child.next() && child.getItem().text == "Ivory (Kirin OS)"
              && child.getItem().isTicked == (material == Material::ivory)
              && meter_material::menuChoice (child.getItem().itemID) == Material::ivory, "ivory choice and tick");
        require (! child.next() && ! parent.next() && ! meter_material::menuChoice (0),
                 "no third action, dismiss is inert");
        checkTexts ("Glass (Hypha)", u8"ガラス（Hypha）");
        checkTexts ("Ivory (Kirin OS)", u8"象牙（Kirin OS）");
    }

    KirinMeterSession meter {};
    KirinWatchDisplay watch {};
    hybrid_vu::State state { observatory::Role::pre, meter, watch };
    hybrid_vu::LayerCache cache;
    juce::Image image (juce::Image::ARGB, 450, 300, true);
    juce::Graphics graphics (image);
    require (state.material == Material::glass, "unconfigured meter starts as glass");
    const auto paint = [&] { cache.paint (graphics, image.getBounds(), state, 1.0f, 0.0f, 0.0f); };
    paint(); paint();
    require (cache.staticBuildsForTest() == 1, "unchanged material reuses the static layer");
    state.material = Material::ivory; paint(); paint();
    require (cache.staticBuildsForTest() == 2, "material change rebuilds exactly once");
    state.material = Material::glass; paint();
    require (cache.staticBuildsForTest() == 3, "return to glass rebuilds exactly once");
}
}
