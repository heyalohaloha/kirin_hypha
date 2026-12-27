#pragma once

namespace hypha::fault
{
enum class Id
{
    none,
    appStart,
    appTimeout,
    appExit,
    appAudio,
    appVersion,
    appVolume,
    source,
    cache,
    recordMismatch,
    schema,
    unknownSource,
    library,
    build,
    interrupted,
    capture,
    reset,
    record,
    allStop,
    write,
    receipt,
    csv,
    prepare,
    settings,
    backup,
    read,
    link,
    attach,
    restore,
    update,
    browser,
    clear,
    project,
};

struct Entry
{
    Id id;
    const char *code, *event, *impact, *action, *recovered;
};

// Stable identifiers. Never recycle an existing number for another remedy.
inline constexpr Entry table[] = {
    { Id::appStart, "HY-APP-01", "APP could not start.", "No new comparison.", "Check playback and press APP.", "The app list opens." },
    { Id::appTimeout, "HY-APP-02", "APP timed out.", "Comparison stopped.", "Press APP, pick the app, match levels.", "APP responds to selection." },
    { Id::appExit, "HY-APP-03", "The helper quit.", "APP comparison stopped.", "After DAW output returns, press APP.", "The helper opens again." },
    { Id::appAudio, "HY-APP-04", "APP audio unavailable.", "App comparison interrupted.", "Check the output device and press APP.", "App audio reaches POST." },
    { Id::appVersion, "HY-APP-05", "Helper version differs.", "APP is unavailable.", "Reopen the DAW or reinstall Hypha.", "APP opens the picker." },
    { Id::appVolume, "HY-APP-06", "Volume not restored.", "Levels may differ.", "Reopen the apps and check Volume Mixer.", "The app is at its original level." },
    { Id::source, "HY-REF-01", "Audio did not load.", "Source unavailable.", "Check the file and select it again.", "The source loads." },
    { Id::cache, "HY-REF-02", "Copy failed.", "Source not ready.", "Check free space and write access.", "The copy completes on retry." },
    { Id::recordMismatch, "HY-REF-03", "Source check failed.", "Reference data unverified.", "Publish again in Kirin OS.", "The source passes verification." },
    { Id::schema, "HY-REF-04", "Unknown format.", "Reference not loaded.", "Update Kirin OS and Hypha.", "Reference sets appear." },
    { Id::unknownSource, "HY-REF-05", "Source rejected.", "Reference unavailable.", "Check the source in Kirin OS.", "The selected source is ready." },
    { Id::library, "HY-REF-06", "Refresh failed.", "List may be incomplete.", "Check items in Kirin OS and refresh.", "All expected items appear." },
    { Id::build, "HY-MEAS-01", "PRE and POST versions differ.", "Pair blocked.", "Install both together and reopen the DAW.", "PRE and POST connect." },
    { Id::interrupted, "HY-MEAS-02", "Measurement stopped.", "Result incomplete.", "Check PRE and POST, then start again.", "A new result appears." },
    { Id::capture, "HY-MEAS-03", "Capture failed.", "No new comparison.", "Play the range and capture again. If it stays, reload Hypha.", "Both sources are ready." },
    { Id::reset, "HY-MEAS-04", "Reset failed.", "Old values may remain.", "Check the meter and reset again.", "The meter clears." },
    { Id::record, "HY-MEAS-05", "Record check failed.", "Check the result.", "Verify the pair and record again.", "Record finishes with a result." },
    { Id::allStop, "HY-MEAS-06", "Stop unconfirmed.", "Recording may continue.", "Check each POST and stop active ones.", "No POST shows Record active." },
    { Id::write, "HY-SAVE-01", "Write failed.", "Save incomplete.", "Check space and folder permissions.", "The new file appears." },
    { Id::receipt, "HY-SAVE-02", "Save unconfirmed.", "A file may exist.", "Check the folder before retrying.", "The result opens from disk." },
    { Id::csv, "HY-SAVE-03", "CSV failed.", "JSON saved.", "Save both again under a new name.", "Both files appear." },
    { Id::prepare, "HY-SAVE-04", "Export failed.", "No new file.", "Reopen the result and save again.", "The export completes." },
    { Id::settings, "HY-SAVE-05", "Setting not saved.", "It may revert.", "Check write access and set it again.", "The setting survives reopening." },
    { Id::backup, "HY-SAVE-06", "Backup unconfirmed.", "Recovery uncertain.", "Save the result in another folder, then reopen Hypha.", "The new copy opens." },
    { Id::read, "HY-SAVE-07", "File check failed.", "Open blocked.", "Check the original or save a new copy.", "The new copy opens." },
    { Id::link, "HY-LINK-01", "Kirin OS link unconfirmed.", "Status unknown.", "Open Kirin OS and check the result.", "The item appears in Kirin OS. See OS-LINK-01." },
    { Id::attach, "HY-LINK-02", "Work link interrupted.", "No attachment.", "Save from MENU and check Work.", "The saved file opens." },
    { Id::restore, "HY-VIEW-01", "Screen settings not restored.", "Audio is unchanged.", "Set them again, then save the project.", "The setting survives reopening." },
    { Id::update, "HY-VIEW-02", "Update check failed.", "Latest version unknown.", "Try again later or check the downloads page.", "The latest version is shown." },
    { Id::browser, "HY-VIEW-03", "Browser did not open.", "Page not shown.", "Check the default browser or copy the official URL.", "The page opens." },
    { Id::clear, "HY-MEAS-07", "CLEAR failed.", "Old TP and Clip may remain.", "Press CLEAR again.", "TP and Clip clear." },
    { Id::project, "HY-VIEW-04", "Saved Hypha settings not read.", "They are not applied.", "Do not save over this project. Update Hypha and reopen it.", "The saved settings return." },
};

constexpr const Entry* find (Id id) noexcept
{
    for (const auto& item : table)
        if (item.id == id) return &item;
    return nullptr;
}

// Different operations may share a remedy. Only the retried operation has recovered.
enum class Operation : unsigned
{
    primary, diagnostic, image, blind, appearance, language, hover, calibration,
    material, chainTime, updatePreference, permission, result
};
struct Trigger
{
    Id id;
    Operation operation;
    constexpr Trigger (Id value = Id::none, Operation source = Operation::primary)
        : id (value), operation (source) {}
    constexpr unsigned bit() const noexcept { return 1u << static_cast<unsigned> (operation); }
};
}
