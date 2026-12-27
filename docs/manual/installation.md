# Installation and Audio Unit sandbox

The macOS PKG installs AU and VST3 into the system plug-in folders. The Windows installer has two forms. The VST3-only installer supports the current user or all users.
The VST3 + AAX installer requires administrator permission and installs both formats for all users. This page lists the folders, what each installer removes first, and
the Audio Unit file-access declaration.

[Back to the README](../../README.md#the-full-manual)

Quick guides: [Mac](installation-mac.md) · [Windows](installation-windows.md) · [Mac（日本語）](installation-mac.ja.md) · [Windows（日本語）](installation-windows.ja.md)

The AAX option applies only to a package explicitly labeled **VST3 + AAX** with both PRE and POST of the same version. Do not infer AAX availability or a loaded version from its installer name alone.

**日本語：Windows のインストール先**  
VST3 のみの版は「このユーザー」または「すべてのユーザー」を選べます。以前のインストール先が引き継がれる場合もあるため、開始前に対象を確認します。AAX を含む版は管理者権限で、全ユーザーに VST3 と AAX を入れます。AAXは **VST3 + AAX** と明記した配布物で、PREとPOSTが同じ版の組になっている場合に限ります。インストールが終わったことと、DAW が新しい PRE／POST を読み込んだことは別です。

## Installation

**Use a mono or stereo track in Hypha 1.1.60.** If a DAW refuses PRE or POST on a surround track, move both
to a track with matching mono or stereo inputs and outputs; the DAW may refuse the insert before Hypha has a window.
A 5.1, 7.1 or ambisonic track is not a supported way to open it in 1.1.60.
Two multi-mono instances are not the same as one stereo insert for SOUND.
日本語：Hypha 1.1.60はモノラル／ステレオ専用です。挿入できない場合は、入出力をモノラル同士または
ステレオ同士にそろえたトラックで、PREとPOSTを挿し直します。


### macOS

1. Download the latest `Kirin-Hypha-<version>-macOS-Universal.pkg` from the [Releases page](https://github.com/heyalohaloha/kirin_hypha/releases).
2. Open the installer package and follow macOS Installer.
   - The package installs **VST3** to `/Library/Audio/Plug-Ins/VST3/`.
   - The package installs **Audio Unit** to `/Library/Audio/Plug-Ins/Components/`.
   - Packages explicitly marked as including **AAX** install it to `/Library/Application Support/Avid/Audio/Plug-Ins/`.
   - The package sets aside supported old user-level and system-level Kirin Hypha PRE/POST copies during installation and removes its retained copies only after verification. Unsupported locations are not removed; confirm the loaded PRE and POST versions.
3. Rescan plugins in your DAW. To check the AU version, use the AU-labelled PRE and POST in the DAW.
   In a host that can load both formats, a working VST3 insert is not an AU check. After reopening
   a project, confirm both AU plug-in versions and the selected PRE before a new comparison.
4. Insert **PRE Kirin Hypha** before your processing chain. The name shown in the DAW can differ from the installed file name.
5. Insert **POST Kirin Hypha** after your processing chain.

The macOS package also contains the helper for comparing audio from another app. A present helper and permission are not the same as successful capture.

### Windows

1. Download the latest `Kirin-Hypha-<version>-Windows-x64-Setup.exe` and its `.sha256` companion
   from the [Releases page](https://github.com/heyalohaloha/kirin_hypha/releases).
2. Close the DAW and run the installer. If the release specifically includes a signed full
   VST3 + AAX installer, that installer requires administrator permission and installs both formats for all users. VST3 goes to
   `%ProgramFiles%\Common Files\VST3`; AAX goes to
   `%ProgramFiles%\Common Files\Avid\Audio\Plug-Ins`.
   - Check the formats listed for the download. The **VST3-only** setup does not update or remove AAX.
     Same-version reinstallation replaces that setup's PRE and POST in the selected install scope.
   - When installing for all users, Setup first moves aside the older current-user VST3 copy belonging to
     the Windows user who started Setup. It removes that copy only after successful installation.
     If Setup is cancelled or fails, it attempts to restore that copy. If Setup reports that recovery
     or cleanup is incomplete, keep the recovery folder and check the Setup log before retrying.
     If an older plug-in is in use, close every DAW and plug-in scanner before trying again.
     Start by double-clicking Setup; using **Run as administrator** with another user's credentials
     means Windows starts it as that other user instead.
3. Start your VST3 DAW or Pro Tools and rescan plug-ins if needed.
4. Insert **PRE Kirin Hypha** before your processing chain and **POST Kirin Hypha** after it.

A current-user VST3 installation uses `%LOCALAPPDATA%\Programs\Common\VST3`. A current-user
install is refused when an all-users installation already exists. To uninstall, close the DAW
and remove **Kirin Hypha** in Windows **Installed apps**. The installer/uninstaller manages its
own standard PRE and POST copies; neither process searches extra DAW scan folders or other users'
folders. Settings, DAW projects and previously saved recordings are not the plug-ins being replaced.
If the DAW still lists an older copy, check the loaded PRE and POST versions and their paths before
moving or deleting any files.

日本語：VST3のみの更新ではAAXを変更しません。全ユーザー用に移行する場合、起動したユーザーの旧VST3は
成功まで一時退避し、中止や失敗時には復旧を試みます。片付けや復旧が未完了なら、退避フォルダを残してログを
確認します。追加の検索先やほかのユーザーの場所は対象外です。古い版が表示されたら、削除する前に
DAWでPREとPOSTの読み込み版とパスを確認します。

The manual VST3 ZIP is a diagnostic and recovery fallback, not the normal installation path.

<a id="after-updating"></a>
## After updating from 1.1.59 / 1.1.59から更新した直後

Before installing, close the DAW normally and keep an independent copy of any project, measurement result or recording history you need. With the DAW open again, use its normal plug-in details to check the **loaded** PRE and POST for the same intended format and version. The installer finishing or the plug-in being present does not show what the DAW loaded.

インストールの前にDAWを通常どおり終了し、必要なプロジェクト・測定結果・録音履歴を別に保存します。開き直したDAWで、**読み込まれた** PREとPOSTの形式と版を両方確かめます。セットアップの完了やファイルの存在だけでは、読み込んだ版は分かりません。

| What you see / 表示 | Next step / 次の操作 |
|---|---|
| The DAW still shows 1.1.59 / 1.1.59のまま | Check both plug-ins with the DAW's ordinary details after reopening. If a standard rescan is needed, follow the DAW's normal procedure. Do not delete duplicate-looking files on that evidence alone. / 開き直したDAWで両方の版を確認。必要なら通常の再スキャンを使い、古く見えるだけでファイルは削除しません。 |
| Only PRE or POST has the new version / 片方だけ新しい | A mixed pair is not an updated comparison. Note both formats and versions; use the intended new pair before making a new result. / 片方ずつの形式と版を確認。同じ新しい組を読み込めたことを確認してから測り直します。 |
| The DAW was still open during Setup / インストール中にDAWが開いていた | Do not assume what loaded. Save any work through the DAW, close it normally, reopen and verify both roles before attempting another update. / 読み込んだ版を推測せず、DAWで必要な保存を行い、終了・再起動して両方を確認してから次を判断します。 |
| PRE and POST are current but Mac APP is not ready / Macで両方更新済みだがAPPは未確認 | Check that the package lists the APP helper and follow the current APP notice. An older active comparison does not show that audio from the updated version works. / パッケージのAPPの構成と、その時点のAPPの案内を確認。前の比較が見えても、更新後の受音は別に確認します。 |

A change back to an older version does not prove an updated project will reopen with the same settings. Keep the original and check only a separate working copy with the documented installer. If Setup reports that it could not continue because of access, space, or endpoint protection, keep the exact notice and Setup log. Do not change security settings to proceed.

旧版に戻しても、新版で保存したプロジェクトが同じ設定で開くとは限りません。元のプロジェクトを保管し、通常のインストーラーを使用する試験は別の写しで行います。権限・空き容量・セキュリティソフトの案内で中止したら、表示とログを残します。保護設定は変更しません。

## Sandbox & privacy (Audio Unit)

The Audio Unit preserves its file-access declaration (`temporary-exception.files.all.read-write`) for
session and plug-in data. Builds without the official update verification key declare no network
access. A deliberately provisioned update build additionally declares `network.client` and the
update protocol marker; signing and packaging gates check these together.

**About AAX in this version / この版のAAXについて**

A Developer build, an install entry or an AAX package by itself does not establish signed retail availability or successful PRE/POST load. Verify the listed installer format and confirm the loaded pair in the intended retail host. Windows long-path handling in the result writer is not a guarantee for installer destinations, network volumes or other applications.

Developer用の組み立て、配置表示、パッケージの存在だけでは一般向けAAXの配布や実際の読み込みを確認したことにはなりません。掲載形式と通常のPro Toolsで読み込んだPRE・POSTを確認します。測定の保存処理が長いパスに対応していても、インストール先、ネットワーク上の保存先、他アプリに適用できるとは限りません。

## Uninstall boundaries
Use the matching [Mac removal guide](installation-mac.md) or [Windows removal guide](installation-windows.md). The APP helper, installer receipts and recovery copies are distinct from the user's measurement files. End APP comparison, close the DAW normally, keep the saved results and settings, and verify the previous and current package's own components rather than deleting shared folders.
