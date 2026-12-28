"""Read-only source preflight for the ordinary v91 user entry boundaries."""
from pathlib import Path
import sys
source=Path(sys.argv[1])/"juce_shell/src"
def read(p): return (source/p).read_text()
blind = read("HyphaBlindScreen.cpp")
titles = read("HyphaJapaneseBlind.cpp")
key = "Save the result as an image"
ja = "結果を画像で保存します"
assert f'{{ "{key}", u8"{ja}" }}' in titles
is_localized = f'saveImage.setTitle (i18n::tr ("{key}"));' in blind
assert is_localized or f'saveImage.setTitle ("{key}");' in blind
assert 'saveImage.setDescription (retention.isNotEmpty() ? retention : saveImage.getTitle());' in blind
assert 'saveImage.setTooltip (saveImage.getDescription());' in blind
assert 'if (! languageChanged && next == shown) return;' in blind
assert 'createAccessibilityHandler' not in read("HyphaTextButton.h")
bad=0
for lang, note, title_want, description_want in (
    ("en","",key,key), ("ja","",ja,ja),
    ("en","Previous result retained",key,"Previous result retained"),
    ("ja","結果を保持",ja,"結果を保持"),
):
    title = ja if lang=="ja" and is_localized else key
    desc = note or title
    result=(title,desc)==(title_want,description_want)
    print(f"{'PASS' if result else 'FAIL'} BLIND modeled title/description {lang} retention={bool(note)}")
    bad += not result
print(f"{4-bad}/4 source-coupled label cases; no screen reader or renderer invoked")
def contrast(name,path,*markers):
 text=read(path)
 assert all(m in text for m in markers), (name,path, [m for m in markers if m not in text])
 print(f"PASS source boundary {name}")
contrast("APP distinct actions","HyphaReferenceAppEntryMenu.h",
         "case Menu::matchCurrent:", "requestInPlaceMatch (generation, pid)",
         "case Menu::chooseDifferent: owner->send (Action::change)",
         "case Menu::end: owner->send (Action::stop)")
contrast("REFERENCE details and chart choice are presentation","HyphaReferenceChartMenu.cpp",
         "if (result == closeChartDetails)", "self->detailsOpen = false;",
         "self->current.checkChartIndex = result - 1;")
contrast("BLIND image form and PNG are separate","HyphaLiveBlindComponent.cpp",
         "void Component::openImageSheet()", "sheet->open (resultFacts());",
         "void Component::chooseImageFile()", 'imageSaveInitialDirectory().getChildFile (name), "*.png", true')
contrast("MEASURE export types are purpose labels","HyphaMeasureSaveSheet.h",
         'automatic ? "Open .hyphameasure in Kirin OS, .csv in a spreadsheet" : "Open .hyphameasure in Kirin OS (no CSV)"',
         'if (! key.isKeyCode (juce::KeyPress::escapeKey) || ! isVisible()) return false;', "invoke (onCancel);")
contrast("saved notice, partial file and Lens notification are distinct","HyphaMeasureOpen.h",
         '"Asks Kirin OS to open the original. Display is not confirmed here."',
         '"JSON saved. CSV could not be saved."',
         'previousCopy ? "previous-auto-open-in-kirin-os" : "measure-open-in-kirin-os"')
contrast("previous copy presentation is not current save","MeasureBackupEditorService.h",
         "void KirinHyphaEditor::showPreviousAutoCopy (std::uint64_t offered)",
         "presentHistoricalCopy (true);")
sys.exit(bool(bad))
