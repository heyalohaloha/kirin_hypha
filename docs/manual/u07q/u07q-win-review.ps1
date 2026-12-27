[CmdletBinding()]
param(
  [Parameter(Mandatory=$true)][ValidatePattern('^[0-9a-f]{40}$')][string]$ExpectedCommit,
  [Parameter(Mandatory=$true)][string]$Source,
  [Parameter(Mandatory=$true)][ValidatePattern('^[0-9a-f]{40}$')][string]$ReviewerCommit,
  [Parameter(Mandatory=$true)][string]$ApprovalRoot,
  [Parameter(Mandatory=$true)][string]$Manifest
)
$ErrorActionPreference = "Stop"
$Src = (Resolve-Path -LiteralPath $Source).Path
$Root = (Resolve-Path -LiteralPath $ApprovalRoot).Path
$InputFile = (Resolve-Path -LiteralPath $Manifest).Path
$Commit = (& git -C $Src rev-parse --verify HEAD)
if ($LASTEXITCODE -ne 0 -or $Commit -cne $ReviewerCommit) { throw "Review checkout does not match the independently pinned reviewer commit." }
$Changed = (& git -C $Src status --porcelain --untracked-files=no)
if ($LASTEXITCODE -ne 0 -or $Changed) { throw "Review checkout is not clean." }
# This script invokes the known local read-only reviewer; no Stage/Collect,
# plugin install, host launch, licensing, or edits to the approval registry.
$Script = Join-Path $Src "scripts\u07q\windows_receipt_review.mjs"
& node $Script $Root $ExpectedCommit $InputFile
exit $LASTEXITCODE
