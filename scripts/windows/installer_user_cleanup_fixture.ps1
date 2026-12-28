# Credential-free fixture for the per-user cleanup that Setup runs as the user who started it.
# It runs the exact -EncodedCommand text embedded in the Inno recipe with Windows PowerShell 5.1
# against a temporary LOCALAPPDATA. Nothing is installed, signed or written to the real profile.
$ErrorActionPreference = "Stop"
. "$PSScriptRoot/installer_payload.ps1"

$recipe = Get-Content -LiteralPath (Join-Path $PSScriptRoot "kirin-hypha-installer.iss") -Raw
function Get-EmbeddedCommand([string]$Name) {
  $start = $recipe.IndexOf("function ${Name}: String;")
  if ($start -lt 0) { throw "Recipe has no $Name" }
  $end = $recipe.IndexOf("end;", $start)
  $chunks = [regex]::Matches($recipe.Substring($start, $end - $start), "'([A-Za-z0-9+/=]+)'") | ForEach-Object { $_.Groups[1].Value }
  return ($chunks -join "")
}
$commands = @{ check = Get-EmbeddedCommand "HyphaUserCleanupCheckCommand"; stage = Get-EmbeddedCommand "HyphaUserStageCommand"
  recover = Get-EmbeddedCommand "HyphaUserRecoverCommand"; finalize = Get-EmbeddedCommand "HyphaUserFinalizeCommand" }
$powershell = Join-Path $env:SystemRoot "System32\WindowsPowerShell\v1.0\powershell.exe"
# The script also reads this AppId's real current-user registration; it must not exist here.
if (@(Find-HyphaUninstallEntries | Where-Object { $_.scope -eq "current-user" }).Count -ne 0) {
  throw "The runner already has a current-user Kirin Hypha registration; run this fixture on a clean runner"
}
$root = Join-Path ([System.IO.Path]::GetTempPath()) ("kirin-hypha-user-cleanup-" + [Guid]::NewGuid().ToString("N"))
$vst3 = Join-Path $root "Programs\Common\VST3"
$hold = Join-Path $root "Programs\Common\Kirin Hypha Setup Recovery"
$script:passed = 0

function Invoke-Cleanup([string]$Mode) {
  # Like Setup's SW_HIDE run: its own hidden console, nothing redirected, and never waited on forever.
  $info = [System.Diagnostics.ProcessStartInfo]::new($powershell,
    "-NoLogo -NoProfile -NonInteractive -ExecutionPolicy Bypass -EncodedCommand " + $commands[$Mode])
  $info.UseShellExecute = $false
  $info.CreateNoWindow = $true
  $info.Environment["LOCALAPPDATA"] = $root
  $process = [System.Diagnostics.Process]::Start($info)
  try {
    if (!$process.WaitForExit(120000)) { $process.Kill(); throw "${Mode}: the cleanup did not finish in 120 seconds" }
    return $process.ExitCode
  }
  finally { $process.Dispose() }
}

function Expect([string]$Label, [string]$Mode, [int]$Code) {
  $actual = Invoke-Cleanup $Mode
  if ($actual -ne $Code) { throw "${Label}: $Mode returned $actual, expected $Code" }
  $script:passed += 1
}

function New-Bundle([string]$Name) {
  $binary = Join-Path $vst3 "$Name.vst3\Contents\x86_64-win\$Name.vst3"
  New-Item -ItemType Directory -Force -Path (Split-Path $binary) | Out-Null
  New-Item -ItemType Directory -Force -Path (Join-Path $vst3 "$Name.vst3\Contents\Resources") | Out-Null
  Set-Content -LiteralPath $binary -Value "binary $Name" -Encoding ascii
  Set-Content -LiteralPath (Join-Path $vst3 "$Name.vst3\Contents\Resources\moduleinfo.json") -Value "{}" -Encoding ascii
  return $binary
}

# Every file below the VST3 root with its hash; links are listed, never followed.
function Get-TreeState {
  if (!(Test-Path -LiteralPath $vst3)) { return "" }
  $items = Get-ChildItem -LiteralPath $vst3 -Recurse -Force | ForEach-Object {
    $relative = $_.FullName.Substring($vst3.Length)
    if ($_.Attributes -band [System.IO.FileAttributes]::ReparsePoint) { "$relative=link" }
    elseif ($_.PSIsContainer) { "$relative=dir" }
    else { "$relative=$(Get-Sha256 $_.FullName)" }
  }
  return (@($items) | Sort-Object) -join "|"
}

function Assert-NoHold([string]$Label) {
  if (Test-Path -LiteralPath $hold) { throw "${Label}: the recovery folder was left behind" }
}

function Assert-NoRole([string]$Label) {
  foreach ($role in @("PRE", "POST")) {
    if (Test-Path -LiteralPath (Join-Path $vst3 "Kirin Hypha $role.vst3")) { throw "${Label}: $role remains" }
  }
}

function Assert-Tree([string]$Label, [string]$Expected) {
  if ((Get-TreeState) -cne $Expected) { throw "${Label}: the VST3 folder changed" }
}

# Setup's successful path: the older copy leaves the scan root, then is deleted after the install.
function Expect-Migrated([string]$Label, [string]$Remaining) {
  Expect $Label "check" 10
  Expect $Label "stage" 11
  Assert-NoRole $Label
  Expect $Label "finalize" 0
  Assert-NoHold $Label
  Assert-Tree $Label $Remaining
}

try {
  foreach ($mode in @("check", "stage", "recover")) { Expect "no VST3 folder" $mode 0 }

  New-Bundle "Kirin Hypha PDC Validation Delay 4096" | Out-Null
  New-Bundle "Other Vendor PRE" | Out-Null
  Set-Content -LiteralPath (Join-Path $vst3 "Kirin Hypha PRE.vst3.txt") -Value "unrelated" -Encoding ascii
  $unrelated = Get-TreeState
  foreach ($mode in @("check", "stage", "recover")) { Expect "only unrelated plug-ins" $mode 0 }
  Assert-NoHold "only unrelated plug-ins"
  Assert-Tree "only unrelated plug-ins" $unrelated

  New-Bundle "Kirin Hypha PRE" | Out-Null
  New-Bundle "Kirin Hypha POST" | Out-Null
  $both = Get-TreeState
  # Setup failed after staging: the older copy returns to its place, byte for byte.
  Expect "failed install" "stage" 11
  Assert-NoRole "failed install"
  Assert-Tree "failed install" $unrelated
  Expect "failed install" "check" 10
  Expect "staged twice" "stage" 23
  Expect "failed install" "recover" 0
  Assert-NoHold "failed install"
  Assert-Tree "failed install" $both
  Expect-Migrated "both roles" $unrelated

  foreach ($held in @("PRE", "POST")) {
    $binaries = @{ PRE = New-Bundle "Kirin Hypha PRE"; POST = New-Bundle "Kirin Hypha POST" }
    $before = Get-TreeState
    $lock = [System.IO.File]::Open($binaries[$held], [System.IO.FileMode]::Open, [System.IO.FileAccess]::Read, [System.IO.FileShare]::None)
    try {
      Expect "$held in use" "stage" 20
      Assert-NoHold "$held in use"
    }
    finally { $lock.Dispose() }
    Assert-Tree "$held in use" $before
    Expect-Migrated "$held released" $unrelated
  }

  # A copy renamed by an older Setup that was interrupted is reported and left for review.
  New-Bundle "Kirin Hypha POST" | Out-Null
  Rename-Item -LiteralPath (Join-Path $vst3 "Kirin Hypha POST.vst3") -NewName "Kirin Hypha POST.vst3.kirin-hypha-removing"
  $renamed = Get-TreeState
  Expect "interrupted older Setup" "check" 10
  Expect "interrupted older Setup" "stage" 23
  Assert-Tree "interrupted older Setup" $renamed
  Remove-Item -LiteralPath (Join-Path $vst3 "Kirin Hypha POST.vst3.kirin-hypha-removing") -Recurse -Force

  # A copy that appeared after staging is never overwritten or deleted.
  New-Bundle "Kirin Hypha PRE" | Out-Null
  Expect "new copy after staging" "stage" 11
  New-Bundle "Kirin Hypha PRE" | Out-Null
  $appeared = Get-TreeState
  Expect "new copy after staging" "recover" 21
  Expect "new copy after staging" "finalize" 22
  Assert-Tree "new copy after staging" $appeared
  if (!(Test-Path -LiteralPath (Join-Path $hold "Kirin Hypha PRE.vst3"))) { throw "new copy after staging: the staged copy was lost" }
  Remove-Item -LiteralPath (Join-Path $vst3 "Kirin Hypha PRE.vst3") -Recurse -Force
  # Unfamiliar content in the recovery folder is never deleted.
  Set-Content -LiteralPath (Join-Path $hold "note.txt") -Value "keep" -Encoding ascii
  Expect "unfamiliar recovery content" "recover" 21
  Expect "unfamiliar recovery content" "finalize" 22
  Remove-Item -LiteralPath (Join-Path $hold "note.txt") -Force
  Expect "unfamiliar content removed" "finalize" 0
  Assert-NoHold "unfamiliar content removed"
  Assert-Tree "unfamiliar content removed" $unrelated

  # Setup succeeded but one file of the older copy was locked: the next Setup is never blocked, a
  # half-deleted copy is never brought back, and the leftover goes once the lock is gone.
  foreach ($held in @("PRE", "POST")) {
    New-Bundle "Kirin Hypha PRE" | Out-Null; New-Bundle "Kirin Hypha POST" | Out-Null
    Expect "leftover $held" "stage" 11
    $lock = [System.IO.File]::Open((Join-Path $hold "Kirin Hypha $held.vst3\Contents\x86_64-win\Kirin Hypha $held.vst3"),
      [System.IO.FileMode]::Open, [System.IO.FileAccess]::Read, [System.IO.FileShare]::None)
    try {
      Expect "leftover $held" "finalize" 24
      Expect "leftover $held still locked" "stage" 0
      Expect "leftover $held still locked" "recover" 0
      Assert-NoRole "leftover $held"
      if (!(Test-Path -LiteralPath $hold)) { throw "leftover ${held}: the locked copy vanished" }
    }
    finally { $lock.Dispose() }
    if ($held -eq "PRE") { Expect "leftover $held released" "stage" 0 }
    else {
      # A per-user copy that exists again is set aside as usual, under a fresh recovery folder.
      New-Bundle "Kirin Hypha PRE" | Out-Null
      $again = Get-TreeState
      Expect "leftover $held, new copy" "stage" 11
      if (Test-Path -LiteralPath "$hold.finished") { throw "leftover ${held}: a stale mark covers the new recovery folder" }
      Expect "leftover $held, new copy" "recover" 0
      Assert-Tree "leftover $held, new copy" $again
      Expect-Migrated "leftover $held, new copy" $unrelated
    }
    Assert-NoHold "leftover $held released"
    if (Test-Path -LiteralPath "$hold.finished") { throw "leftover ${held}: the mark was left behind" }
    Assert-Tree "leftover $held released" $unrelated
  }

  # The mark cannot be written: nothing is deleted, and the older copy stays whole for review.
  New-Bundle "Kirin Hypha PRE" | Out-Null; New-Bundle "Kirin Hypha POST" | Out-Null
  $whole = Get-TreeState
  Expect "mark not writable" "stage" 11
  New-Item -ItemType Directory -Path "$hold.finished" | Out-Null
  Expect "mark not writable" "finalize" 22
  Remove-Item -LiteralPath "$hold.finished" -Force
  Expect "mark not writable" "recover" 0
  Assert-Tree "mark not writable" $whole
  Expect-Migrated "mark writable again" $unrelated
  # A mark that is left alone and locked never stops a Setup that has nothing to set aside.
  Set-Content -LiteralPath "$hold.finished" -Value "installed" -Encoding ascii
  $lock = [System.IO.File]::Open("$hold.finished", [System.IO.FileMode]::Open, [System.IO.FileAccess]::Read, [System.IO.FileShare]::None)
  try { Expect "mark left alone" "stage" 0 } finally { $lock.Dispose() }
  New-Bundle "Kirin Hypha PRE" | Out-Null
  Expect-Migrated "mark left alone, new copy" $unrelated
  if (Test-Path -LiteralPath "$hold.finished") { throw "mark left alone: the mark was left behind" }

  # A single-file module carrying a bundle name is migrated too.
  Set-Content -LiteralPath (Join-Path $vst3 "Kirin Hypha PRE.vst3") -Value "single-file module" -Encoding ascii
  Expect-Migrated "single-file module" $unrelated

  # A link inside a bundle is removed as a link; its target outside the bundle survives.
  $outside = Join-Path $root "outside"
  New-Item -ItemType Directory -Force -Path $outside | Out-Null
  Set-Content -LiteralPath (Join-Path $outside "keep.txt") -Value "keep" -Encoding ascii
  $keep = Get-Sha256 (Join-Path $outside "keep.txt")
  New-Bundle "Kirin Hypha PRE" | Out-Null
  New-Item -ItemType Junction -Path (Join-Path $vst3 "Kirin Hypha PRE.vst3\Contents\Resources\linked") -Target $outside | Out-Null
  Expect-Migrated "link inside a bundle" $unrelated
  # A bundle that is itself a link is not followed, moved or removed.
  $linked = Join-Path $vst3 "Kirin Hypha POST.vst3"
  New-Item -ItemType Junction -Path $linked -Target $outside | Out-Null
  Expect "bundle is a link" "stage" 30
  Assert-NoHold "bundle is a link"
  if (!(Test-Path -LiteralPath $linked)) { throw "bundle is a link: the link was removed" }
  & cmd.exe /d /c rd $linked
  if (!(Test-Path -LiteralPath (Join-Path $outside "keep.txt")) -or (Get-Sha256 (Join-Path $outside "keep.txt")) -ne $keep) {
    throw "link: the link target was changed"
  }
  Assert-Tree "final" $unrelated
  Write-Host "[hypha-user-cleanup-fixture] $($script:passed) checks passed"
}
finally {
  if (Test-Path -LiteralPath $root) { & cmd.exe /d /c rd /s /q $root | Out-Null }
}
