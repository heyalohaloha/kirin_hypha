# Mac: install, update or remove Kirin Hypha

How to install Kirin Hypha on a Mac, update from 1.1.59, check what loaded and remove it.

## First installation
Use the macOS Universal package listed for the version on [Kirin Hypha Releases](https://github.com/heyalohaloha/kirin_hypha/releases). Quit the DAW normally, open the package in macOS Installer and follow the prompts. Check the listed formats before proceeding: the regular AU and VST3 are separate; AAX requires a package that explicitly lists AAX. When you next open the DAW, check the loaded PRE and POST, not just the installer’s completion message.

## Updating from 1.1.59
Keep a copy of the original project and any saved results. Close the DAW and install 1.1.60 using the installer. On a copy of the project, check that the returned PRE and POST are both the intended format and version. Select the pair before comparing. If APP is not ready after both plug-ins are current, check the helper listed for this package and follow the current APP notice. The old helper, an earlier comparison or a visible entry is not proof that the updated app's sound arrived. Do not replace the helper, modify system permissions or remove its setup yourself.

## If a plug-in does not appear
Check the format the DAW supports and the one the package includes. For AU in Logic Pro, use the ordinary [Logic Pro Plug-in Manager](https://support.apple.com/en-gb/122179). Rescan only if the host’s standard procedure calls for it. An old listed version or a mixed PRE/POST pair does not justify deleting files with similar names. Record the exact message and the loaded format and version of each role.

## If installation cannot finish
If the DAW or a scan is still open, save work and close it normally before checking the next step. If Installer reports insufficient permission or disk space, retain the message. Have the authorised administrator review permission; for space, make room with the Mac’s ordinary Storage controls or contact support. Do not change protections or search other users’ folders.

In the installer with recovery support, existing package bundles are kept on the same target volume until every newly installed bundle is verified. The next attempt can restore old bundles from an interrupted transaction; an incomplete new bundle may be kept separately. If the installer asks you to close the DAW and its audio helper, close them normally before retrying. Keep the recovery records and Installer log if the recovery is incomplete. There is no need to delete recovery folders or adjust permissions yourself. Check the PRE and POST versions after a successful installation.

If preinstallation fails, the installer attempts to restore every previous bundle it moved. If restoration is incomplete, the log identifies the retained backup. Supported same-volume plug-in folder links are kept intact. Unsupported user Library locations are left unchanged and listed in the log; verify the loaded version in your DAW. For an unsupported cross-volume location or a changed link, retain the recovery copy and contact support; do not delete the original manually.

## Removing the plug-in
End the APP comparison and confirm the return to DAW output, then quit the DAW and any plug-in scanner normally. A hidden picker does not mean the helper has stopped. After the host has quit, the helper should retire with its control connection; if HyphaAppHelper.app is still running, quit it normally and contact Kirin support if it does not close. Do not use a forced termination as evidence of successful removal.

No standalone Mac uninstaller is included in this package definition. Use the documented removal procedure for the exact package and formats, or ask Kirin support before removing files. Use the table to identify installed items; do not remove the enclosing folders.

| Item | Standard location / scope |
|---|---|
| AU PRE and POST | System Components folder: Kirin Hypha PRE.component and Kirin Hypha POST.component |
| VST3 PRE and POST | System VST3 folder: Kirin Hypha PRE.vst3 and Kirin Hypha POST.vst3 |
| AAX PRE and POST | System Avid Audio Plug-Ins folder: Kirin Hypha PRE.aaxplugin and Kirin Hypha POST.aaxplugin, only for an explicitly AAX package |
| APP audio helper | System Application Support, Kirin Hypha/APP/HyphaAppHelper.app |
| Included notices | Kirin Hypha/Legal, when supplied |
| Previous installer recovery | Kirin Hypha/installer-previous; retain until successful restoration or removal is verified |

The older 1.1.59 package used the same PRE/POST bundle families, and its VST3 names (PRE Kirin Hypha.vst3 and POST Kirin Hypha.vst3) may be present. The 1.1.60 installer moves those two aside when it adds the new names; a manual copy from the ZIP does not, so quit the DAW and remove both old VST3 bundles first. An update's recovery procedure is not an uninstaller. Check the precise package and loaded versions if an older copy is still visible; do not remove the enclosing folders or unrelated plug-ins.

If removal was attempted with the DAW open, close it normally, then verify the result with the matching removal procedure before reopening the DAW. Preserve DAW projects, saved measurement files (including .hyphameasure and CSV), recordings, backups, calibration and settings. Reinstalling does not prove that previous settings were read or that older bundles are gone; check a copy of the project and the loaded PRE/POST formats and versions. A plug-in missing from a DAW is not proof that all associated components were removed. Keep the installer log until removal or restoration is verified.

[Installation reference and standard destinations](installation.md)
