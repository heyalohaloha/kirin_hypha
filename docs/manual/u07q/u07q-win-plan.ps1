[CmdletBinding()]
param(
  [ValidateSet("Plan","Build","Stage","Collect")][string]$Action = "Plan",
  [Parameter(Mandatory=$true)][ValidatePattern('^[0-9a-f]{40}$')][string]$ExpectedCommit,
  [Parameter(Mandatory=$true)][ValidateNotNullOrEmpty()][string]$Source,
  [ValidateNotNullOrEmpty()][string]$BuildDir = "C:\hypha-u07q-windows-build",
  [ValidateNotNullOrEmpty()][string]$TrialDir = "C:\hypha-u07q-windows-evidence",
  [ValidateSet("REAPER","Cubase","Sonar","StudioPro")][string]$HostName = "REAPER",
  [string]$TrialId = "",
  [string]$PreBundle = "",
  [string]$PostBundle = "",
  [string]$EvidenceDir = ""
)
$ErrorActionPreference = "Stop"
$Expected = $ExpectedCommit.ToLowerInvariant()
function Within([string]$Child,[string]$Parent) {
  if (-not $Parent.EndsWith("\")) { $Parent += "\" }
  return $Child.StartsWith($Parent,[System.StringComparison]::OrdinalIgnoreCase)
}
function Canonical([string]$Path) { return [IO.Path]::GetFullPath($Path).TrimEnd('\') }
$Src = Canonical $Source
$Build = Canonical $BuildDir
$Trial = Canonical $TrialDir
foreach ($p in @($Src,$Build,$Trial)) {
  if ($p -match '^[A-Za-z]:$' -or $p -match '^C:\\k180(\\|$)') { throw "Not a Hypha-only location: $p" }
}
if ($Src -ieq $Build -or $Src -ieq $Trial -or $Build -ieq $Trial -or
    (Within $Build $Src) -or (Within $Trial $Src) -or
    (Within $Trial $Build) -or (Within $Build $Trial)) { throw "Use distinct source, build and trial roots." }
$Configure = @("-S",(Join-Path $Src "juce_shell"),"-B",$Build,"-G","Visual Studio 17 2022","-A","x64","-DKIRIN_HYPHA_U07Q=ON","-DKIRIN_HYPHA_APP_REF_TRIAL=OFF","-DKIRIN_HYPHA_AAX_DISTRIBUTION_BUILD=OFF","-DKIRIN_HYPHA_BUILD_UI_RENDER_TESTS=ON")
$BuildArgs = @("--build",$Build,"--config","Release","--target","KirinHyphaPRE_VST3","KirinHyphaPOST_VST3","kirin_u07q_clock","kirin_u07q_taps","kirin_u07q_bridge")
$TestArgs = @("--test-dir",$Build,"-C","Release","-R","^kirin_u07q_(clock|taps|bridge)$","--output-on-failure")
function Exec([string]$Cmd,[string[]]$Arguments) {
  & $Cmd @Arguments
  if ($LASTEXITCODE -ne 0) { throw "$Cmd failed: $LASTEXITCODE" }
}
function AssertRegularPath([string]$Root) {
  for ($Item = Get-Item -LiteralPath $Root -Force; $null -ne $Item; $Item = $Item.Parent) {
    if ($Item.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw "Reparse-point path rejected." }
  }
}
function GetFiles([string]$Root) {
  $Tree = Get-ChildItem -LiteralPath $Root -Recurse -Force
  if ($Tree | Where-Object { $_.Attributes -band [IO.FileAttributes]::ReparsePoint }) { throw "Reparse-point entry rejected: $Root" }
  return @($Tree | Where-Object { -not $_.PSIsContainer -and -not $_.Name.StartsWith(".") } | Sort-Object FullName)
}
if ($Action -eq "Plan") {
  [pscustomobject]@{ action=$Action; expected=$Expected; source=$Src; build=$Build; trial=$Trial;
    host=$HostName; configure=$Configure; build_argv=$BuildArgs; ctest_argv=$TestArgs;
    stage_suffix="host\trial\bundles"; collect_suffix="host\trial\evidence";
    launch="Operator only; no app launch, install, or write in Plan" } | ConvertTo-Json -Depth 6
  return
}
AssertRegularPath $Src
$Observed = (& git -C $Src rev-parse --verify HEAD)
if ($LASTEXITCODE -ne 0 -or ($Observed -cne $Expected)) { throw "Candidate source does not match $Expected" }
$trackedDiff = (& git -C $Src status --porcelain --untracked-files=no)
if ($LASTEXITCODE -ne 0 -or $trackedDiff) { throw "Requested source is not a clean frozen checkout." }
$BuildReceipt = Join-Path $Build "u07q-windows-build-receipt.json"
if ($Action -eq "Build") {
  if (Test-Path -LiteralPath $Build) { throw "Build root already used; choose a new isolated root." }
  AssertRegularPath (Split-Path $Build -Parent)
  Exec cmake $Configure
  Exec cmake $BuildArgs
  Exec ctest $TestArgs
  [pscustomobject]@{ commit=$Expected; architecture="x64"; configuration="Release"; qualification="isolated-tests" } |
    ConvertTo-Json -Compress | Set-Content -LiteralPath $BuildReceipt -Encoding UTF8
  return
}
AssertRegularPath $Build
if (-not (Test-Path -LiteralPath $BuildReceipt -PathType Leaf) -or
    ((Get-Item -LiteralPath $BuildReceipt -Force).Attributes -band [IO.FileAttributes]::ReparsePoint)) {
  throw "Missing or invalid build receipt."
}
$receipt = Get-Content -LiteralPath $BuildReceipt -Raw | ConvertFrom-Json
if ($receipt.commit -cne $Expected -or $receipt.architecture -cne "x64" -or
    $receipt.configuration -cne "Release" -or $receipt.qualification -cne "isolated-tests") { throw "Build receipt mismatch." }
if ($TrialId -notmatch '^[A-Za-z0-9][A-Za-z0-9_-]{0,95}$') { throw "Pass a one-trial, path-safe identifier." }
$TrialBase = Join-Path (Join-Path $Trial $HostName) $TrialId
$Leaf = if ($Action -eq "Stage") { "bundles" } else { "evidence" }
$Dest = Join-Path $TrialBase $Leaf
$Existing = $TrialBase
while (-not (Test-Path -LiteralPath $Existing -PathType Container)) {
  $Parent = Split-Path $Existing -Parent
  if (-not $Parent -or $Parent -ieq $Existing) { throw "Trial drive is not available." }
  $Existing = $Parent
}
AssertRegularPath $Existing
if (Test-Path -LiteralPath $Dest) { throw "Existing trial artifact cannot be overwritten." }
if ($Action -eq "Stage") {
  $Pre = Canonical $PreBundle; $Post = Canonical $PostBundle
  foreach ($Pair in @(@($Pre,"Kirin Hypha PRE.vst3"),@($Post,"Kirin Hypha POST.vst3"))) {
    if (-not (Within $Pair[0] $Build) -or (Split-Path $Pair[0] -Leaf) -cne $Pair[1] -or
        -not (Test-Path -LiteralPath $Pair[0] -PathType Container)) { throw "Use exact built bundles under the private build." }
    AssertRegularPath $Pair[0]
    if (@(GetFiles $Pair[0] | Where-Object { $_.Name -eq "KirinU07QBridge.dll" }).Count -ne 1) { throw "Expected one U07Q bridge per bundle." }
  }
  [IO.Directory]::CreateDirectory($TrialBase) | Out-Null
  AssertRegularPath $TrialBase
  New-Item -ItemType Directory -Path $Dest | Out-Null
  Copy-Item -LiteralPath $Pre,$Post -Destination $Dest -Recurse
} else {
  $Evidence = Canonical $EvidenceDir
  if (-not (Test-Path -LiteralPath $Evidence -PathType Container)) { throw "Missing trial evidence root." }
  AssertRegularPath $Evidence
  $Seen = GetFiles $Evidence
  $Names = @("evidence.json","A.f32","B.f32","M.f32","callbacks.csv")
  foreach ($n in $Names) { if (@($Seen | Where-Object { $_.DirectoryName -ieq $Evidence -and $_.Name -ceq $n }).Count -ne 1) { throw "Incomplete trial: $n (preserve original; no pass)." } }
  $ReportPath = Join-Path $Evidence "evidence.json"
  $ReportSha = (Get-FileHash -Algorithm SHA256 -LiteralPath $ReportPath).Hash.ToLowerInvariant()
  $Report = Get-Content -LiteralPath $ReportPath -Raw | ConvertFrom-Json
  if ((Get-FileHash -Algorithm SHA256 -LiteralPath $ReportPath).Hash.ToLowerInvariant() -cne $ReportSha) {
    throw "Evidence changed before collecting (preserve original; no pass)."
  }
  if ($Report.commit -cne $Expected -or $Report.source -cne "clean source") {
    throw "Evidence candidate mismatch (preserve original; no pass)."
  }
  # TrialId is a private destination label. The UUID inside this producer's
  # evidence and its actual source folder must be the same, even with an alias.
  $UUID = Split-Path $Evidence -Leaf
  if ($UUID -cnotmatch '^[0-9a-f]{32}$' -or $Report.trial -cne $UUID) {
    throw "Evidence UUID mismatch (preserve original; no pass)."
  }
  $HostPattern = switch ($HostName) {
    "REAPER" { '^REAPER(?:64)?$' }
    "Cubase" { '^Cubase(?: ?[1-9][0-9]*(?:\.[0-9]+)*)?$' }
    "Sonar" { '^(?:Sonar|Cakewalk(?: Sonar)?)$' }
    "StudioPro" { '^Studio (?:One|Pro)$' }
  }
  foreach ($Endpoint in @($Report.pre,$Report.post,$Report.tap_a,$Report.tap_b)) {
    if (-not $Endpoint -or $Endpoint.wrapper -ne 2 -or $Endpoint.architecture -cne "x86_64" -or
        $Endpoint.os_build -cnotmatch '^Windows [0-9]+\.[0-9]+\.[0-9]+\.[0-9]+$' -or
        $Endpoint.executable -notmatch $HostPattern -or $Endpoint.executable -cne $Report.post.executable -or
        $Endpoint.host_version -cne $Report.post.host_version -or -not $Endpoint.host_version) {
      throw "Evidence host/format mismatch (preserve original; no pass)."
    }
  }
  foreach ($n in @("A.f32","B.f32","M.f32","callbacks.csv")) {
    $Declared = $Report.PSObject.Properties["${n}_sha256"]
    $Actual = (Get-FileHash -Algorithm SHA256 -LiteralPath (Join-Path $Evidence $n)).Hash.ToLowerInvariant()
    if (-not $Declared -or $Declared.Value -cne $Actual) { throw "Evidence digest mismatch: $n (preserve original; no pass)." }
  }
  [IO.Directory]::CreateDirectory($TrialBase) | Out-Null
  AssertRegularPath $TrialBase
  New-Item -ItemType Directory -Path $Dest | Out-Null
  foreach ($n in $Names) { Copy-Item -LiteralPath (Join-Path $Evidence $n) -Destination $Dest }
  if ((Get-FileHash -Algorithm SHA256 -LiteralPath (Join-Path $Dest "evidence.json")).Hash.ToLowerInvariant() -cne $ReportSha) {
    throw "Copied evidence.json differs (preserve original; no pass)."
  }
  foreach ($n in @("A.f32","B.f32","M.f32","callbacks.csv")) {
    $Copied = (Get-FileHash -Algorithm SHA256 -LiteralPath (Join-Path $Dest $n)).Hash.ToLowerInvariant()
    if ($Report.PSObject.Properties["${n}_sha256"].Value -cne $Copied) {
      throw "Copied evidence differs: $n (preserve original; no pass)."
    }
  }
}
@(GetFiles $Dest | ForEach-Object { [pscustomobject]@{ file=$_.FullName.Substring($Dest.Length + 1); bytes=$_.Length;
  sha256=(Get-FileHash -Algorithm SHA256 -LiteralPath $_.FullName).Hash.ToLowerInvariant() } }) |
  ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $Dest "SHA256-receipt.json") -Encoding UTF8
Write-Output $Dest
