#pragma once
#include "HyphaFaultCodes.h"
#include "HyphaLanguage.h"
#include <map>

namespace hypha::fault
{
// The sentences live outside the function that reads them, as plain constant text.
struct Line { Id id; const char* key; Operation operation = Operation::primary; };
inline constexpr Line lines[] = {
    { Id::allStop, "All Stop could not be confirmed. Check POSTs still recording." },
    { Id::attach, "Work unavailable. Not attached; save from MENU." },
    { Id::attach, "Not attached to Work. Save it from MENU instead." },
    { Id::attach, "Work connection changed. Not attached; save from MENU." },
    { Id::backup, "Backup unavailable. Reopen Hypha to retry" },
    { Id::backup, "Measurement backup could not be confirmed. Save the result to another writable folder." },
    { Id::browser, "Could not open the browser" },
    { Id::browser, "Browser not opened. Check default browser" },
    { Id::build, "PRE and POST are different versions. Quit and reopen the DAW. If it stays, install Hypha again." },
    { Id::build, "Different PRE and POST versions.\nQuit and reopen the DAW." },
    { Id::build, "Reopen DAW: PRE/POST version mismatch" },
    { Id::build, "BLOCKED PRE POST BUILD MISMATCH" },
    { Id::cache, "TEMPORARY STORAGE UNAVAILABLE" },
    { Id::cache, "NOT ENOUGH DISK SPACE" },
    { Id::cache, "REFERENCE COPY FAILED" },
    { Id::cache, "Not enough disk space" },
    { Id::cache, "Reference copy failed" },
    { Id::cache, "NOT ENOUGH DISK SPACE / FREE DISK SPACE" },
    { Id::cache, "REFERENCE COPY FAILED / CHECK TEMPORARY STORAGE" },
    { Id::capture, "The capture request could not be sent. Try again after it is released." },
    { Id::capture, "Meter engine not ready. Reload Hypha" },
    { Id::capture, "Capture failed. Try again." },
    { Id::capture, "Capture could not start. Check the current pair and comparisons." },
    { Id::capture, "PRE and POST did not capture the same full range. Return to playback and capture again." },
    { Id::capture, "The comparison could not be prepared. Capture again." },
    { Id::capture, "The prepared comparison could not open. Return to playback and capture again." },
    { Id::csv, "JSON saved. CSV could not be saved." },
    { Id::csv, "Saved .hyphameasure, not .csv. Press Save result to save both." },
    { Id::csv, "JSON copy saved; no CSV. Copy with a new name." },
    { Id::interrupted, "Measurement interrupted. Check PRE and POST before measuring again." },
    { Id::interrupted, "Measurement did not complete." },
    { Id::library, "B UPDATE FAILED" },
    { Id::library, "CHECK SET NOT REFRESHED" },
    { Id::library, "REFERENCE NOT REFRESHED" },
    { Id::library, "A Kirin OS item was not read. Prepare it again in Kirin OS." },
    { Id::library, "CHECK SET NOT REFRESHED / A REMAINS LIVE" },
    { Id::library, "REFERENCE NOT REFRESHED / A REMAINS LIVE" },
    { Id::link, "Cannot confirm Kirin OS" },
    { Id::link, "Kirin OS connection not confirmed" },
    { Id::link, "Kirin OS could not receive the request" },
    { Id::link, "Could not send the open request to Kirin OS." },
    { Id::link, "KIRIN OS DID NOT RESPOND" },
    { Id::link, "No reply from Kirin OS" },
    { Id::link, "Kirin OS has not replied" },
    { Id::link, "KIRIN OS DID NOT RESPOND / A REMAINS LIVE" },
    { Id::link, "Kirin OS open unconfirmed." },
    { Id::prepare, "Export failed. Try saving again." },
    { Id::prepare, "The image could not be made; try again" },
    { Id::read, "The saved result is no longer here." },
    { Id::read, "The saved result is empty." },
    { Id::read, "The saved result could not be read." },
    { Id::read, "The file at the saved location has changed." },
    { Id::receipt, "Could not verify the save. Check the chosen folder before saving again." },
    { Id::record, "Pair not confirmed when Record closed" },
    { Id::record, "Final measurement unavailable" },
    { Id::record, "Record closed with diagnostic data only" },
    { Id::recordMismatch, "REFERENCE DATA NOT VERIFIED" },
    { Id::recordMismatch, "SOURCE CHANGED / PREPARE AGAIN IN KIRIN OS" },
    { Id::recordMismatch, "SOURCE FORMAT CHANGED / VERIFY IN KIRIN OS" },
    { Id::recordMismatch, "REFERENCE PUBLICATION INVALID / PUBLISH AGAIN IN KIRIN OS" },
    { Id::recordMismatch, "SOURCE RECORD DOES NOT MATCH" },
    { Id::recordMismatch, "Source record does not match" },
    { Id::recordMismatch, "Publication not read" },
    { Id::recordMismatch, "SOURCE RECORD DOES NOT MATCH / PREPARE AGAIN IN KIRIN OS" },
    { Id::reset, "Reset failed. Retry Reset Meter Session" },
    { Id::clear, "TP / Clip not cleared. Retry CLEAR" },
    { Id::restore, "Saved MEASURE view is missing or invalid. Showing the default." },
    { Id::project, "Could not read the saved Hypha settings. Reopen a copy saved with a compatible version." },
    { Id::schema, "REFERENCE FORMAT UNREADABLE / UPDATE KIRIN OS AND HYPHA" },
    { Id::schema, "REFERENCE SETS NOT READ" },
    { Id::library, "Some Kirin OS sets were not read. Update Kirin OS and Hypha." },
    { Id::schema, "Kirin OS's Reference sets were not read" },
    { Id::schema, "SOURCE RECORD NOT READ" },
    { Id::schema, "Source record not read" },
    { Id::schema, "SOURCE RECORD NOT READ / UPDATE KIRIN OS AND HYPHA" },
    { Id::schema, "REFERENCE SETS NOT READ / UPDATE KIRIN OS AND HYPHA" },
    { Id::settings, "VU calibration could not be saved. Previous setting retained.", Operation::calibration },
    { Id::settings, "Rounds setting could not be saved" },
    { Id::settings, "Image saved; names and folder not remembered" },
    { Id::settings, "Image saved; folder not remembered" },
    { Id::settings, "Names could not be remembered" },
    { Id::settings, "Image saved; names could not be remembered" },
    { Id::settings, "Update check preference could not be saved", Operation::updatePreference },
    { Id::settings, "Permission was not saved. It is still off.", Operation::permission },
    { Id::settings, "Permission is off here, but the change could not be saved.", Operation::permission },
    { Id::settings, "Footer chain time changed for this session only", Operation::chainTime },
    { Id::settings, "Hover help changed for this session only", Operation::hover },
    { Id::settings, "Language changed for this session only", Operation::language },
    { Id::settings, "Meter finish changed for this session only", Operation::material },
    { Id::settings, "Jungle Mode changed for this session only", Operation::appearance },
    { Id::settings, "Jungle Mode could not be saved by this Hypha version", Operation::appearance },
    { Id::source, "Cannot find the file" },
    { Id::source, "Cannot analyze the file" },
    { Id::source, "KIRIN OS COULD NOT ANALYZE THE FILE / RETRY IN KIRIN OS" },
    { Id::source, "REFERENCE FILE UNAVAILABLE" },
    { Id::source, "SOURCE UNAVAILABLE" },
    { Id::source, "Audio could not be read" },
    { Id::source, "B STOPPED / CHECK FILE LOCATION IN KIRIN OS" },
    { Id::source, "B STOPPED / FORMAT UNREADABLE / CHECK FILE" },
    { Id::source, "B STOPPED / AUDIO READ FAILED / CHECK FILE" },
    { Id::source, "FILE UNREADABLE" },
    { Id::source, "AUDIO INVALID" },
    { Id::source, "ANALYSIS FAILED" },
    { Id::source, "SOURCE COULD NOT BE OPENED" },
    { Id::source, "AUDIO COULD NOT BE DECODED / CHECK THE AUDIO FILE IN KIRIN OS" },
    { Id::source, "SOURCE COULD NOT BE OPENED / CHECK THE LOCATION IN KIRIN OS" },
    { Id::source, "V STOPPED / AUDIO COULD NOT BE DECODED / CHECK THE AUDIO FILE IN KIRIN OS" },
    { Id::source, "V STOPPED / SOURCE COULD NOT BE OPENED / CHECK THE LOCATION IN KIRIN OS" },
    { Id::source, "C STOPPED / CHECK THE AUDIO FILE LOCATION IN KIRIN OS" },
    { Id::source, "C STOPPED / AUDIO FORMAT COULD NOT BE READ / CHECK THE FILE IN KIRIN OS" },
    { Id::source, "C STOPPED / AUDIO READ FAILED / CHECK THE FILE IN KIRIN OS" },
    { Id::source, "AUDIO READ FAILED / CHECK THE FILE IN KIRIN OS" },
    { Id::source, "AUDIO READ FAILED" },
    { Id::source, "V STOPPED / AUDIO READ FAILED / CHECK THE FILE IN KIRIN OS" },
    { Id::recordMismatch, "THE FILE'S REAL LENGTH DIFFERS" },
    { Id::source, "SOURCE COULD NOT BE OPENED / CHECK THE SOURCE IN KIRIN OS" },
    { Id::source, "SOURCE UNAVAILABLE / CHECK THE SOURCE IN KIRIN OS" },
    { Id::recordMismatch, "C SPECTRUM NOT SHOWN / THE FILE'S REAL LENGTH DIFFERS" },
    { Id::recordMismatch, "C SPECTRUM NOT SHOWN / THE FILE'S REAL LENGTH DIFFERS / VERIFY IN KIRIN OS" },
    { Id::unknownSource, "SOURCE NOT USABLE IN HYPHA" },
    { Id::unknownSource, "Not usable in Hypha" },
    { Id::unknownSource, "NO REASON CODE" },
    { Id::unknownSource, "SEE THE REASON CODE" },
    { Id::unknownSource, "SOURCE NOT USABLE IN HYPHA / NO REASON CODE" },
    { Id::unknownSource, "SOURCE NOT USABLE IN HYPHA / NO REASON CODE / CHOOSE ANOTHER SOURCE" },
    { Id::update, "Update reply not verified" },
    { Id::update, "The update reply could not be verified; use the official downloads page" },
    { Id::update, "Update check not sent. Try again later" },
    { Id::update, "Update check failed; use the official downloads page" },
    { Id::update, "Update check failed" },
    { Id::update, "No update reply" },
    { Id::update, "No usable update reply; check the connection or use the official downloads page" },
    { Id::write, "The save folder is not available. Choose a different folder. Nothing was saved.", Operation::result },
    { Id::write, "Neither file was saved. Choose another writable folder with free space.", Operation::result },
    { Id::write, "The result was not saved. Choose another writable folder with free space.", Operation::result },
    { Id::write, "The SOUND result was not saved. Choose another writable folder with free space.", Operation::result },
    { Id::write, "This folder cannot be written; choose another" },
    { Id::write, "Cannot write to folder. Check access.", Operation::blind },
    { Id::write, "Image not saved. Save again to another folder.", Operation::image },
    { Id::write, "Folder unavailable. Save again to another folder.", Operation::image },
    { Id::write, "The file could not be written; check free space" },
    { Id::write, "Record file could not be written" },
};

// Legacy producers supply either a catalog key or the already localized line.
// Never infer a fault from a substring of a track name or a progress message.
inline Trigger trigger (const juce::String& text)
{
    if (text.isEmpty()) return Id::none;
    static const auto keys = []
    {
        std::map<juce::String, Trigger> result;
        for (const auto& line : lines)
        {
            const Trigger issue { line.id, line.operation };
            result.emplace (line.key, issue);
            result.emplace (i18n::translate (line.key, i18n::Language::japanese), issue);
        }
        return result;
    }();
    const auto it = keys.find (text);
    if (it != keys.end()) return it->second;
    return {};
}

inline Id fromNotice (const juce::String& text) { return trigger (text).id; }
}
