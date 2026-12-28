# Runs only as the Windows user who started Setup (Inno ExecAsOriginalUser).
# Check: 0 none, 10 found. Stage: 0 none, 11 staged, 20 old copy in use and unchanged.
# Recover: 0 restored, 21 cannot restore without overwriting. Finalize: 0 done,
# 22 cleanup needs review, 24 only the finished older copy is left. 23 interrupted state needs review; 30 cannot check; 31 invalid mode.
$ErrorActionPreference = 'Stop'
try {
  $common = Join-Path $env:LOCALAPPDATA 'Programs\Common'
  $root = Join-Path $common 'VST3'
  $hold = Join-Path $common 'Kirin Hypha Setup Recovery'
  # Written once Setup has succeeded: from then on the held copy only waits to be deleted.
  $done = $hold + '.finished'
  $key = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\{B3301A1C-4782-4E36-9B4D-89CC6C5B701E}_is1'
  $roles = @('Kirin Hypha PRE.vst3', 'Kirin Hypha POST.vst3')
  $cmd = Join-Path $env:SystemRoot 'System32\cmd.exe'
  function Safe-Directory([string]$Path) {
    if (-not (Test-Path -LiteralPath $Path)) { return $true }
    $info = Get-Item -LiteralPath $Path -Force
    return ($info.PSIsContainer -and -not ($info.Attributes -band [System.IO.FileAttributes]::ReparsePoint))
  }
  function Exact-Bundle([string]$Path) {
    if (-not (Test-Path -LiteralPath $Path)) { return $true }
    $info = Get-Item -LiteralPath $Path -Force
    return (-not ($info.Attributes -band [System.IO.FileAttributes]::ReparsePoint))
  }
  function Hold-IsKnown {
    if (-not (Safe-Directory $hold)) { return $false }
    return (@(Get-ChildItem -LiteralPath $hold -Force | Where-Object { $roles -cnotcontains $_.Name }).Count -eq 0)
  }
  # One rename, or nothing: Move-Item falls back to copying file by file when a DAW holds one of
  # them, which would leave the older copy split between the two folders.
  function Move-Whole([string]$From, [string]$To) {
    if (Test-Path -LiteralPath $From -PathType Container) { [System.IO.Directory]::Move($From, $To) }
    else { [System.IO.File]::Move($From, $To) }
  }
  function Restore-Old {
    if (-not (Hold-IsKnown)) { return $false }
    foreach ($name in $roles) {
      $stage = Join-Path $hold $name
      $old = Join-Path $root $name
      if ((Test-Path -LiteralPath $stage) -and ((Test-Path -LiteralPath $old) -or -not (Exact-Bundle $stage))) { return $false }
    }
    foreach ($name in $roles) {
      $stage = Join-Path $hold $name
      if (Test-Path -LiteralPath $stage) { Move-Whole $stage (Join-Path $root $name) }
    }
    Remove-Item -LiteralPath $hold # empty only; keep unfamiliar content
    return $true
  }
  function Remove-HyphaUserTree([string]$Path) {
    if (-not (Exact-Bundle $Path)) { return $false }
    if (Test-Path -LiteralPath $Path -PathType Leaf) {
      Remove-Item -LiteralPath $Path -Force
    }
    elseif (Test-Path -LiteralPath $Path) {
      # rd removes nested junctions/links themselves rather than following them.
      $ErrorActionPreference = 'Continue'
      & $cmd /d /c rd /s /q $Path 2>&1 | Out-Null
      $ErrorActionPreference = 'Stop'
    }
    return (-not (Test-Path -LiteralPath $Path))
  }
  function Remove-Finished {
    foreach ($name in $roles) {
      if (-not (Remove-HyphaUserTree (Join-Path $hold $name))) { return $false }
    }
    # A per-user copy that exists again keeps its own registration.
    if ($found.Count -eq 0 -and (Test-Path -LiteralPath $key)) { Remove-Item -LiteralPath $key -Recurse -Force }
    if ($found.Count -eq 0 -and (Test-Path -LiteralPath $key)) { return $false }
    Remove-Item -LiteralPath $hold
    if (Test-Path -LiteralPath $done) { Remove-Item -LiteralPath $done -Force }
    return $true
  }
  if (-not (Safe-Directory $common) -or -not (Safe-Directory $root)) { exit 30 }
  $registered = Test-Path -LiteralPath $key
  $legacyHold = @($roles | Where-Object { Test-Path -LiteralPath (Join-Path $root ($_ + '.kirin-hypha-removing')) })
  $found = @($roles | Where-Object { Test-Path -LiteralPath (Join-Path $root $_) })
  $held = Test-Path -LiteralPath $hold
  $finished = $held -and (Test-Path -LiteralPath $done -PathType Leaf)
  if ($Mode -eq 'check') {
    if ($held -or $legacyHold.Count -gt 0 -or $registered -or $found.Count -gt 0) { exit 10 }
    exit 0
  }
  if ($Mode -eq 'recover') {
    if (-not $held -or $finished) { exit 0 } # a finished copy is never brought back
    try { if (Restore-Old) { exit 0 } } catch {}
    exit 21
  }
  if ($Mode -eq 'finalize') {
    if (-not $held -or -not (Hold-IsKnown)) { exit 22 }
    # An unrelated new per-user copy must never lose its registration.
    if ($found.Count -gt 0) { exit 22 }
    try { Set-Content -LiteralPath $done -Value 'installed' -Encoding ascii } catch {}
    # Without the mark a half-deleted copy could be brought back later, so nothing is deleted.
    if (-not (Test-Path -LiteralPath $done -PathType Leaf)) { exit 22 }
    try { if (Remove-Finished) { exit 0 } } catch {}
    exit 24
  }
  if ($Mode -ne 'stage') { exit 31 }
  if ($finished -and (Hold-IsKnown)) {
    try { if (Remove-Finished) { $held = $false; $registered = Test-Path -LiteralPath $key } } catch {}
    # Still locked: it is outside the plug-in folders, so it never blocks an update.
    if ($held -and $found.Count -eq 0 -and $legacyHold.Count -eq 0) { exit 0 }
  }
  if ($held -or $legacyHold.Count -gt 0) { exit 23 }
  if ($found.Count -eq 0 -and -not $registered) { exit 0 }
  # A stale mark must not cover the copy that is set aside next; alone, it never stops Setup.
  if (Test-Path -LiteralPath $done) { Remove-Item -LiteralPath $done -Force }
  foreach ($name in $found) {
    if (-not (Exact-Bundle (Join-Path $root $name))) { exit 30 }
  }
  # Recovery is beside VST3, never in a DAW scan root. No file or registration
  # is deleted before the installer has confirmed that Setup succeeded.
  New-Item -ItemType Directory -Path $hold | Out-Null
  try {
    foreach ($name in $found) {
      Move-Whole (Join-Path $root $name) (Join-Path $hold $name)
    }
    exit 11
  } catch {
    try { if (Restore-Old) { exit 20 } } catch {}
    exit 21
  }
} catch {
  exit 30
}
