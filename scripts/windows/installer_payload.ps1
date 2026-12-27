# Installed-payload checks shared by the lifecycle, the upgrade matrix and their fixtures.
# Functions return only structured records; native tool output goes to the host log.

$HyphaAppUninstallKey = '{B3301A1C-4782-4E36-9B4D-89CC6C5B701E}_is1'

function Resolve-RequiredFile([string]$Value, [string]$Label) {
  $resolved = Resolve-Path -LiteralPath $Value -ErrorAction SilentlyContinue
  if ($null -eq $resolved -or !(Test-Path -LiteralPath $resolved.Path -PathType Leaf)) {
    throw "Missing ${Label}: $Value"
  }
  return $resolved.Path
}

function Resolve-RequiredDirectory([string]$Value, [string]$Label) {
  $resolved = Resolve-Path -LiteralPath $Value -ErrorAction SilentlyContinue
  if ($null -eq $resolved -or !(Test-Path -LiteralPath $resolved.Path -PathType Container)) {
    throw "Missing ${Label}: $Value"
  }
  return $resolved.Path
}

function Get-Sha256([string]$FilePath) {
  return (Get-FileHash -LiteralPath $FilePath -Algorithm SHA256).Hash.ToLower()
}

function Get-SignatureRecord([string]$Role, [string]$FilePath, [string]$Expected) {
  $signature = Get-AuthenticodeSignature -FilePath $FilePath
  $actual = [string]$signature.Status
  if ($Expected -eq "signed" -and $actual -ne "Valid") {
    throw "Invalid Authenticode signature for ${Role}: $actual ($FilePath)"
  }
  if ($Expected -eq "unsigned" -and $actual -ne "NotSigned") {
    throw "Unsigned CI candidate unexpectedly has signature status $actual for ${Role}: $FilePath"
  }
  $record = [ordered]@{
    role = $Role
    file_name = [System.IO.Path]::GetFileName($FilePath)
    status = $actual
    sha256 = Get-Sha256 $FilePath
  }
  if ($null -ne $signature.SignerCertificate) {
    $record.signer_subject = $signature.SignerCertificate.Subject
    $record.signer_thumbprint = $signature.SignerCertificate.Thumbprint
  }
  if ($null -ne $signature.TimeStamperCertificate) {
    $record.timestamp_subject = $signature.TimeStamperCertificate.Subject
    $record.timestamp_thumbprint = $signature.TimeStamperCertificate.Thumbprint
  }
  if ($Expected -eq "signed" -and ($null -eq $record.timestamp_thumbprint -or $null -eq $record.signer_thumbprint)) {
    throw "Signed ${Role} has no signer or timestamp evidence: $FilePath"
  }
  return $record
}

function Resolve-AaxWraptool([string]$Requested) {
  $candidates = @(
    $Requested,
    (Join-Path $env:ProgramFiles "PACEAntiPiracy\Eden\Fusion\Current\bin\wraptool.exe"),
    (Join-Path $env:ProgramFiles "PACEAntiPiracy\Eden\Fusion\Versions\6\bin\wraptool.exe")
  ) | Where-Object { $_ -ne "" }
  foreach ($candidate in $candidates) {
    if (Test-Path -LiteralPath $candidate -PathType Leaf) {
      return (Resolve-Path -LiteralPath $candidate).Path
    }
  }
  throw "PACE wraptool.exe is required to verify an AAX installer"
}

# PACE prints diagnostics on stdout. Capture them and write them to the host so they can never
# join the signature records returned through the pipeline; the exit code is the result.
# stderr is left on the host stream untouched.
function Invoke-HyphaPaceVerification([string]$Wraptool, [string]$Role, [string]$Binary) {
  $output = @(& $Wraptool verify --localonly --in $Binary)
  $exitCode = $LASTEXITCODE
  foreach ($line in $output) { Write-Host "[pace $Role] $line" }
  if ($exitCode -ne 0) {
    throw "PACE verification failed for installed $Role AAX binary (exit $exitCode)"
  }
}

function Wait-PathState([string]$PathValue, [bool]$Present, [string]$Label) {
  for ($attempt = 0; $attempt -lt 60; $attempt += 1) {
    if ((Test-Path -LiteralPath $PathValue) -eq $Present) { return }
    Start-Sleep -Milliseconds 500
  }
  throw "Timed out waiting for ${Label}: $PathValue"
}

function Resolve-HyphaUninstaller([string]$Root) {
  $uninstallers = @(Get-ChildItem -LiteralPath $Root -File -Filter "unins*.exe" -ErrorAction Stop)
  if ($uninstallers.Count -ne 1) {
    throw "Expected exactly one Kirin Hypha uninstaller, found $($uninstallers.Count)"
  }
  return $uninstallers[0].FullName
}

# Registrations of this AppId only; other products and diagnostics with similar names are ignored.
function Find-HyphaUninstallEntries {
  $roots = @(
    @{ scope = "current-user"; path = "Registry::HKEY_CURRENT_USER\Software\Microsoft\Windows\CurrentVersion\Uninstall" },
    @{ scope = "all-users"; path = "Registry::HKEY_LOCAL_MACHINE\Software\Microsoft\Windows\CurrentVersion\Uninstall" },
    @{ scope = "all-users-32"; path = "Registry::HKEY_LOCAL_MACHINE\Software\WOW6432Node\Microsoft\Windows\CurrentVersion\Uninstall" }
  )
  $entries = @()
  foreach ($root in $roots) {
    $key = Join-Path $root.path $HyphaAppUninstallKey
    if (!(Test-Path -LiteralPath $key)) { continue }
    $item = Get-ItemProperty -LiteralPath $key
    $entries += [pscustomobject]@{
      scope = $root.scope
      key = $key
      display_version = [string]$item.DisplayVersion
      uninstall_string = [string]$item.UninstallString
    }
  }
  return $entries
}

# Verification only. Enumerate owned PRE/POST directories; do not walk a
# reparse point or treat a successful binary hash as the full shipping tree.
function Get-HyphaOwnedBundleBytes([string]$Bundle, [string]$Label) {
  $top = Get-Item -LiteralPath $Bundle -Force -ErrorAction Stop
  if (!$top.PSIsContainer -or ($top.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
    throw "$Label is not a regular bundle root"
  }
  $root = $top.FullName
  $files = [Collections.Generic.Dictionary[string,string]]::new([StringComparer]::Ordinal)
  $dirs = [Collections.Generic.Queue[string]]::new()
  $dirs.Enqueue($root)
  while ($dirs.Count -gt 0) {
    $dir = $dirs.Dequeue()
    foreach ($entry in @(Get-ChildItem -LiteralPath $dir -Force -ErrorAction Stop)) {
      if ($entry.Attributes -band [IO.FileAttributes]::ReparsePoint) {
        throw "$Label contains a linked payload entry"
      }
      $relative = $entry.FullName.Substring($root.Length + 1)
      if ($entry.PSIsContainer) {
        $files.Add("D:$relative", "")
        $dirs.Enqueue($entry.FullName)
      } else {
        $files.Add("F:$relative", (Get-Sha256 $entry.FullName))
      }
    }
  }
  return ,$files
}

function Assert-HyphaOwnedBundleBytes([string]$Installed, [string]$Source, [string]$Label) {
  $expected = Get-HyphaOwnedBundleBytes $Source "source $Label"
  $observed = Get-HyphaOwnedBundleBytes $Installed "installed $Label"
  if ($expected.Count -ne $observed.Count) { throw "$Label installed tree count differs from source" }
  foreach ($key in $expected.Keys) {
    if (!$observed.ContainsKey($key) -or $observed[$key] -cne $expected[$key]) {
      throw "$Label installed tree entry differs: $key"
    }
  }
}

function Assert-Payload([string]$InstalledRoot, [string]$SourceRoot, [string]$Signing) {
  $records = @()
  foreach ($role in @("PRE", "POST")) {
    $bundleName = "Kirin Hypha ${role}.vst3"
    $relativeBinary = "Contents\x86_64-win\$bundleName"
    $sourceBinary = Resolve-RequiredFile (Join-Path (Join-Path $SourceRoot $bundleName) $relativeBinary) "source $role binary"
    $installedBinary = Resolve-RequiredFile (Join-Path (Join-Path $InstalledRoot $bundleName) $relativeBinary) "installed $role binary"
    $sourceHash = Get-Sha256 $sourceBinary
    $installedHash = Get-Sha256 $installedBinary
    if ($sourceHash -ne $installedHash) {
      throw "$role installed payload hash mismatch: $installedHash != $sourceHash"
    }
    Assert-HyphaOwnedBundleBytes (Join-Path $InstalledRoot $bundleName) (Join-Path $SourceRoot $bundleName) "$role VST3"
    $records += Get-SignatureRecord "installed $role VST3 binary" $installedBinary $Signing
  }
  return $records
}

# The AAX signing run verified PACE with the iLok and recorded each signed binary's hash in its
# signed provenance. A byte-identical binary carries that signature, so later checks need no iLok.
# The record must be the one the installer manifest names by hash (distribution.aax_identity).
function Get-HyphaPaceRecord([string]$PathValue, [string]$ExpectedSha256) {
  $recordPath = Resolve-RequiredFile $PathValue "PACE signing record"
  if ($ExpectedSha256 -cnotmatch '^[0-9a-f]{64}$' -or (Get-Sha256 $recordPath) -cne $ExpectedSha256) {
    throw "PACE signing record is not the signed AAX provenance the installer manifest names"
  }
  $record = Get-Content -LiteralPath $recordPath -Raw | ConvertFrom-Json
  if ($record.signing.pace_verified -ne $true) { throw "PACE signing record does not record PACE verification" }
  $hashes = @{}
  foreach ($role in @("PRE", "POST")) {
    $match = @($record.bundles | Where-Object { $_.role -ceq $role -and $_.pace_verified -eq $true })
    if ($match.Count -ne 1 -or [string]$match[0].sha256 -cnotmatch '^[0-9a-f]{64}$') {
      throw "PACE signing record has no verified $role binary"
    }
    $hashes[$role] = [string]$match[0].sha256
  }
  return $hashes
}

function Assert-AaxPayload([string]$InstalledRoot, [string]$SourceRoot, [string]$Wraptool, [hashtable]$PaceVerified = $null) {
  $records = @()
  foreach ($role in @("PRE", "POST")) {
    $bundleName = "Kirin Hypha ${role}.aaxplugin"
    $relativeBinary = "Contents\x64\$bundleName"
    $sourceBinary = Resolve-RequiredFile (Join-Path (Join-Path $SourceRoot $bundleName) $relativeBinary) "source $role AAX binary"
    $installedBinary = Resolve-RequiredFile (Join-Path (Join-Path $InstalledRoot $bundleName) $relativeBinary) "installed $role AAX binary"
    $sourceHash = Get-Sha256 $sourceBinary
    $installedHash = Get-Sha256 $installedBinary
    if ($sourceHash -ne $installedHash) {
      throw "$role installed AAX hash mismatch: $installedHash != $sourceHash"
    }
    Assert-HyphaOwnedBundleBytes (Join-Path $InstalledRoot $bundleName) (Join-Path $SourceRoot $bundleName) "$role AAX"
    $records += Get-SignatureRecord "installed $role AAX binary" $installedBinary "signed"
    if ($null -ne $PaceVerified) {
      if ($PaceVerified[$role] -cne $installedHash) {
        throw "installed $role AAX binary differs from the PACE-verified signing record"
      }
    } else {
      Invoke-HyphaPaceVerification $Wraptool $role $installedBinary
    }
  }
  return $records
}
