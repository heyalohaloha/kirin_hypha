# Read-only by default. With -BuildUnsigned, produces only a diagnostic build; does not install or sign.
[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][ValidatePattern('^[0-9a-f]{40}$')][string]$Commit,
    [string]$ExternalSdk, [switch]$LicenseConfirmed, [switch]$BuildUnsigned, [switch]$WithoutAax
)
$ErrorActionPreference = 'Stop'
if ($env:OS -ne 'Windows_NT' -or [Runtime.InteropServices.RuntimeInformation]::OSArchitecture.ToString() -ne 'X64') {
    throw 'Use the intended native Windows x64 build host.'
}
$root = (git rev-parse --show-toplevel)
if ($LASTEXITCODE -ne 0 -or !$root) { throw 'Cannot identify working copy.' }
Push-Location -LiteralPath $root
try {
    $actual = (git rev-parse HEAD)
    if ($LASTEXITCODE -ne 0 -or $actual -cne $Commit) { throw 'This is not the requested exact source.' }
    $dirty = @(git status --porcelain=v1 --untracked-files=normal)
    if ($LASTEXITCODE -ne 0 -or $dirty.Count -ne 0) { throw 'Use a separate clean checkout; do not reset this one.' }
    $entry = 'scripts/build_hypha.mjs'
    $flags = @('--platform','windows','--arch','x64','--build-id',('qa-'+$Commit.Substring(0,12)))
    if ($WithoutAax) {
        $flags += '--without-aax'
    } else {
        if (!$LicenseConfirmed -or [string]::IsNullOrWhiteSpace($ExternalSdk) -or !(Test-Path -LiteralPath $ExternalSdk -PathType Container)) {
            throw 'For the four-format diagnostic, use an authorized external SDK root. -WithoutAax makes only VST3.'
        }
        $sdk = (Resolve-Path -LiteralPath $ExternalSdk).Path
        $prefix = [IO.Path]::GetFullPath($root).TrimEnd([IO.Path]::DirectorySeparatorChar) + [IO.Path]::DirectorySeparatorChar
        if (($sdk + [IO.Path]::DirectorySeparatorChar).StartsWith($prefix,[StringComparison]::OrdinalIgnoreCase)) {
            throw 'SDK must remain outside this repository.'
        }
        $flags += @('--sdk',$sdk,'--license-confirmed')
    }
    if (!$BuildUnsigned) { $flags += '--dry-run' }
    & node $entry @flags
    if ($LASTEXITCODE -ne 0) { throw 'Build entry did not succeed.' }
} finally { Pop-Location }
