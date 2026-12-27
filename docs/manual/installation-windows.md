# Windows: install, update or remove Kirin Hypha

How to install Kirin Hypha on Windows, update from 1.1.59, check what loaded and remove it.

## First installation
Use the matching Windows installer and its checksum from [Kirin Hypha Releases](https://github.com/heyalohaloha/kirin_hypha/releases). Close the DAW and any ordinary plug-in scanning first. The VST3-only installer offers installation for the current user or all users. Use the explicitly labeled VST3 + AAX installer only for that combination; it installs both formats for all users. Installing VST3 alone does not update or remove AAX.

## Updating from 1.1.59
Keep the original project and saved measurement files separately. Close the DAW before running Setup. An all-users update may set aside the old current-user copy; if Setup stops, it attempts restoration. If Setup says restoration or cleanup is incomplete, keep the recovery folder and the Setup log. Do not delete the old copy to force a retry. If Setup says the new version is installed and ready to use but part of the older copy is left, you can use the new version as it is; the next Setup tries to delete the rest again. Reopen the DAW and check that PRE and POST both loaded the intended version and format. A visible but older AAX entry after a VST3-only update is not an AAX update.

## If a plug-in or APP does not appear
Check the installed format and the DAW’s usual plug-in list. Use only the host’s normal rescan, if needed. Check the loaded PRE and POST versions before assuming a stale listing is a duplicate. APP selection or an older comparison does not show that audio arrived or that output returned to the DAW.

## If Setup stops
Save your work and close the DAW normally if its plug-in is in use. If Setup cannot verify the previous installation, permission is insufficient, or there is too little disk space, retain the message and log. Ask the authorised administrator to review permission; use the usual Windows Storage controls or support for a space problem. An incomplete update is not a clean rollback unless Setup establishes restoration. Do not change system protections or manually clean a recovery folder.

When updating the same installation scope, Setup sets the previous plug-ins aside until it verifies the newly installed binaries. If Setup lists a DAW or scanner that is using the plug-in, save your work and close it normally before continuing. If verification or recovery cannot finish, retain the Setup log and the Kirin Hypha Setup Same Scope Recovery folder. Contact support before deleting or replacing either copy. If Setup stops partway, it puts the previous plug-ins back and keeps what the stopped attempt had copied in that folder, under names ending in .interrupted; the next successful Setup removes the ones it created. The VST3-only package leaves an existing AAX installation unchanged.

## Uninstall
End APP comparison and confirm normal DAW output. Close the DAW and plug-in scanner normally, then use Windows [Settings → Apps → Installed apps](https://support.microsoft.com/en-us/windows/apps/uninstall-or-remove-apps-and-programs-in-windows), select **Kirin Hypha** and choose **Uninstall** for the matching entry. This manages the package’s own standard copies, not other users’ folders, extra scan folders or an independent AAX package. Keep projects, settings, measurements and recordings; preserve an incomplete-recovery folder and Setup log until the outcome is understood.

The installer records its own standard VST3 PRE/POST copies in the selected current-user or all-users scope. An explicitly VST3 + AAX package also includes the two all-users AAX bundles. Included legal notices and the package's uninstaller belong to its installation record. The sources use the same installer identity for the VST3-only and combined packages; a visible Installed apps entry alone does not identify every format in its existing installation record. If installations from both packages or different scopes are present, verify the installed formats and ask support before removing any other copy.

If removal was attempted with the DAW open, save and close it normally and follow the matching removal procedure again if required. Reopening a DAW and finding a missing entry is not proof that other formats, older user copies or independent packages were removed. The 1.1.59 installer source has the same standard PRE/POST families and installer identity; actual older installer records and extra directories are not proven removed by the new uninstaller.

Do not delete the volume recovery receipt (app-direct-mute.json) or a retained recovery folder yourself. They support recovery of previous state; if the output has not returned, contact support before uninstalling. Keep measurement results (.hyphameasure, CSV), automatic measurement backups, DAW projects, recordings, calibration and settings separate from the installed plug-ins. Reinstalling does not prove that a previous setting was read; use a separate copy of a project to verify the loaded PRE and POST and retained settings.

[Installation reference and standard destinations](installation.md)
