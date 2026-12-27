// Package script generator. Fixed bundle names only; transaction is on target volume.
// Tests run the same generated scripts against an isolated alternate volume.
const allowed = new Set([
 ...['PRE','POST'].flatMap(role=>[
  `Library/Audio/Plug-Ins/Components/Kirin Hypha ${role}.component`,
  `Library/Audio/Plug-Ins/VST3/${role} Kirin Hypha.vst3`,
  `Library/Audio/Plug-Ins/VST3/Kirin Hypha ${role}.vst3`,
  `Library/Application Support/Avid/Audio/Plug-Ins/Kirin Hypha ${role}.aaxplugin`]),
 'Library/Application Support/Kirin Hypha/APP/HyphaAppHelper.app'
]);
const helper='Library/Application Support/Kirin Hypha/APP/HyphaAppHelper.app';
const quote=s=>"'"+s.replaceAll("'","'\\''")+"'";
function paths(list){
 if(!Array.isArray(list)||!list.length||new Set(list).size!==list.length||list.some(p=>!allowed.has(p)))throw Error('Invalid package recovery paths');
 return list.map(quote).join('|');
}
export function buildInstallerRecoveryScripts({version,teamId,signed,systemPaths,requiredPaths}){
 if(!/^\d+\.\d+\.\d+$/.test(version)||!/^[A-Z0-9]{10}$/.test(teamId)||typeof signed!=='boolean')throw Error('Invalid package recovery identity');
 paths(systemPaths); paths(requiredPaths);
 const sys=paths([...allowed]);
 if(requiredPaths.some(p=>!systemPaths.includes(p)))throw Error('Required path not in system paths');
 const userPaths=systemPaths.filter(p=>p!==helper), user=paths([...allowed].filter(p=>p!==helper));
 const common=`#!/bin/sh
set -eu
fail() { echo "Kirin Hypha installer: $*" >&2; exit 1; }
root=$(cd -P "${'\$'}{3:-/}" && pwd -P) || fail "target volume unavailable"
prefix=${'\$'}{root%/}
base="$prefix/Library/Application Support/Kirin Hypha/installer-previous"
safe_dir() {
  [ -d "$1" ] && [ ! -L "$1" ] && [ "$(cd -P "$1" && pwd -P)" = "$1" ]
}
make_dir() {
  if [ -e "$1" ] || [ -L "$1" ]; then safe_dir "$1" || fail "unsafe directory"; else
    make_dir "$(dirname "$1")"
    mkdir "$1" || fail "cannot create recovery directory"
  fi
}
known() {
  case "$1" in
    Users/*)
      localrest=${'\$'}{1#Users/}
      localuser=${'\$'}{localrest%%/*}
      [ -n "$localuser" ] && [ "$localuser" != "." ] && [ "$localuser" != ".." ] || return 1
      case "$localuser" in *[!A-Za-z0-9._-]*) return 1;; esac
      case "${'\$'}{localrest#*/}" in ${user}) return 0;; *) return 1;; esac;;
    ${sys}) return 0;;
    *) return 1;;
  esac
}
safe_move() {
  safe_dir "$(dirname "$1")" || fail "unsafe source parent"
  [ -d "$1" ] && [ ! -L "$1" ] || fail "source is not a regular bundle directory"
  make_dir "$(dirname "$2")"
  [ ! -e "$2" ] && [ ! -L "$2" ] || fail "destination already exists"
  [ "$(/usr/bin/stat -f %d "$1")" = "$(/usr/bin/stat -f %d "$(dirname "$2")")" ] || fail "cross-volume move refused"
  /bin/mv "$1" "$2" || fail "cannot move bundle; original location or backup preserved"
}
make_dir "$(dirname "$base")"
if [ ! -e "$base" ] && [ ! -L "$base" ]; then
  (umask 077; mkdir "$base")
fi
safe_dir "$base" || fail "unsafe recovery directory"
if [ "$(/usr/bin/id -u)" = 0 ]; then
  [ "$(/usr/bin/stat -f %u "$base")" = 0 ] || fail "recovery directory is not root-owned"
  /bin/chmod 700 "$base"
fi
tab=$(printf '\t')
active=""
for candidate in "$base"/active-*; do
  [ -e "$candidate" ] || [ -L "$candidate" ] || continue
  [ -z "$active" ] || fail "multiple previous transactions"
  safe_dir "$candidate" || fail "invalid transaction directory"
  active="$candidate"
done
validate_manifest() {
  [ -f "$active/manifest" ] && [ ! -L "$active/manifest" ] || fail "missing transaction manifest"
  while IFS="$tab" read -r state rel; do
    case "$state" in present|absent) ;; *) fail "unknown transaction state";; esac
    known "$rel" || fail "unknown path in transaction"
  done < "$active/manifest"
  [ -z "$(cut -f2 "$active/manifest" | sort | uniq -d)" ] || fail "duplicate transaction path"
}
# Resolve only the parent of an allowlisted system bundle. Never follow a bundle
# symlink itself. An alternate test/installation root cannot escape its namespace.
resolve_current() {
  known "$1" || return 1
  nominal="$prefix/$1"
  case "$1" in Users/*) printf '%s\n' "$nominal"; return;; esac
  parent="$(dirname "$nominal")"
  if [ ! -d "$parent" ]; then printf '%s\n' "$nominal"; return; fi
  physical="$(cd -P "$parent" && pwd -P)" || return 1
  if [ "$root" != / ]; then
    case "$physical/" in "$root/"*) ;; *) return 1;; esac
  fi
  printf '%s/%s\n' "$physical" "$(basename "$nominal")"
}
# Pin a link's physical destination in the private transaction before moving.
# A changed link is never an authority to overwrite the new referent.
current_for() {
  selected="$(resolve_current "$1")" || return 1
  pin="$active/canonical/$1"
  if [ -e "$pin" ] || [ -L "$pin" ]; then
    [ -f "$pin" ] && [ ! -L "$pin" ] || return 1
    [ "$(cat "$pin")" = "$selected" ] || return 1
  else
    [ "$selected" = "$prefix/$1" ] || return 1
  fi
  printf '%s\n' "$selected"
}
# System bundles on a separate physical volume use an owned hold on that volume.
# The central transaction keeps the exact destination and device receipt.
external_location() {
  parent="$(dirname "$(dirname "$1")")"
  printf '%s/.kirin-hypha-previous-%s\n' "$parent" "${'\$'}{active##*/active-}"
}
owned_hold() {
  safe_dir "$1" || return 1
  [ "$(/usr/bin/stat -f %u "$1")" = "$(/usr/bin/id -u)" ] || return 1
  [ "$(/usr/bin/stat -f %Lp "$1")" = 700 ] || return 1
}
prepare_external() {
  selected="$1"; rel="$2"; physical_parent="$(dirname "$selected")"
  [ -d "$physical_parent" ] || return 0
  dev="$(/usr/bin/stat -f %d "$physical_parent")" || fail "cannot read target volume"
  central_dev="$(/usr/bin/stat -f %d "$active")" || fail "cannot read transaction volume"
  [ "$dev" != "$central_dev" ] || return 0
  case "$rel" in Users/*) fail "user volume cannot be moved";; esac
  hold="$(external_location "$selected")"
  [ "$(/usr/bin/stat -f %d "$(dirname "$hold")")" = "$dev" ] || fail "no same-volume backup parent"
  if [ ! -e "$hold" ] && [ ! -L "$hold" ]; then
    (umask 077; mkdir "$hold") || fail "cannot create volume backup; no old bundle moved here"
  fi
  owned_hold "$hold" || fail "volume backup not owned or unsafe"
  [ "$(/usr/bin/stat -f %d "$hold")" = "$dev" ] || fail "backup on a different volume"
  receipt="$active/volume/$rel"
  make_dir "$(dirname "$receipt")"
  printf '%s\n%s\n' "$dev" "$hold" > "$receipt"
}
volume_for() {
  rel="$1"; selected="$2"
  receipt="$active/volume/$rel"
  if [ ! -e "$receipt" ] && [ ! -L "$receipt" ]; then
    printf '%s\n' "$active"; return
  fi
  [ -f "$receipt" ] && [ ! -L "$receipt" ] || return 1
  dev="$(sed -n '1p' "$receipt")"
  hold="$(sed -n '2p' "$receipt")"
  [ "$hold" = "$(external_location "$selected")" ] || return 1
  owned_hold "$hold" || return 1
  [ "$(/usr/bin/stat -f %d "$(dirname "$selected")")" = "$dev" ] || return 1
  [ "$(/usr/bin/stat -f %d "$hold")" = "$dev" ] || return 1
  printf '%s\n' "$hold"
}
restore_row() {
  state="$1"; rel="$2"
  restored="$active/restored/$rel"
  [ ! -f "$restored" ] || return 0
  current="$(current_for "$rel")" || fail "bundle destination changed; backup preserved"
  location="$(volume_for "$rel" "$current")" || fail "previous volume unavailable; backup preserved"
  old="$location/previous/$rel"
  if [ "$state" = absent ]; then
    if [ -e "$current" ] || [ -L "$current" ]; then safe_move "$current" "$location/interrupted/$rel"; fi
  elif [ -e "$old" ] || [ -L "$old" ]; then
    if [ -e "$current" ] || [ -L "$current" ]; then safe_move "$current" "$location/interrupted/$rel"; fi
    safe_move "$old" "$current"
  fi
  make_dir "$(dirname "$restored")"
  : > "$restored"
}
restore_previous() {
  if [ ! -e "$active/manifest" ] && [ ! -L "$active/manifest" ]; then
    [ -z "$(ls -A "$active")" ] || fail "transaction is missing its manifest"
    recovered="$base/recovered-${'\$'}{active##*/active-}"
    safe_move "$active" "$recovered"
    active=""
    return 0
  fi
  validate_manifest
  incomplete=0
  while IFS="$tab" read -r state rel; do
    # A failed/missing disk cannot prevent other independent volumes restoring.
    if ! (restore_row "$state" "$rel"); then
      incomplete=1
      echo "Kirin Hypha installer: retained recovery for $rel" >&2
      receipt="$active/volume/$rel"
      if [ -f "$receipt" ] && [ ! -L "$receipt" ]; then sed -n '2p' "$receipt" >&2; fi
    fi
  done < "$active/manifest"
  [ "$incomplete" = 0 ] || fail "one or more volumes still need recovery; transaction preserved"
  recovered="$base/recovered-${'\$'}{active##*/active-}"
  safe_move "$active" "$recovered"
  active=""
}
`;
 const pre=common+`
# An active helper on the boot volume is not forcibly killed by an installer.
if [ "$root" = / ] && /usr/bin/pgrep -x HyphaAppHelper >/dev/null 2>&1; then
  fail "Save your work, close the DAW and Hypha audio helper, then run the installer again"
fi
if [ -n "$active" ]; then restore_previous; fi
active=$(mktemp -d "$base/active-${version}-$(date +%Y%m%d%H%M%S)-XXXXXX")
# A preinstall error after a rename must never strand the old bundle.
# Disable the trap before restoring, including error paths inside restore_previous.
rollback_on_exit() {
  status="$1"
  trap - 0 HUP INT TERM
  if [ "$status" != 0 ] && [ -n "$active" ]; then
    recovery_path="$active"
    if (restore_previous); then
      echo "Kirin Hypha installer: preinstall failed; previous bundles restored" >&2
    else
      echo "Kirin Hypha installer: automatic recovery incomplete; preserved backup: $recovery_path" >&2
    fi
  fi
  exit "$status"
}
trap 'rollback_on_exit "$?"' 0
trap 'exit 129' HUP
trap 'exit 130' INT
trap 'exit 143' TERM
safe_dir "$active" || fail "unsafe new transaction"
: > "$active/manifest"
preflight_system() {
  known "$1" || fail "unknown package bundle"
  current="$(resolve_current "$1")" || fail "unsafe system bundle destination"
  if [ "$current" != "$prefix/$1" ]; then
    pin="$active/canonical/$1"
    make_dir "$(dirname "$pin")"
    printf '%s\n' "$current" > "$pin"
  fi
  prepare_external "$current" "$1"
  volume_for "$1" "$current" >/dev/null || fail "volume backup unavailable"
}
# Preflight every system destination before moving any old bundle.
${systemPaths.map(p=>'preflight_system '+quote(p)).join('\n')}
backup() {
  known "$1" || fail "unknown package bundle"
  current="$(current_for "$1")" || fail "unsafe or changed bundle destination"
  location="$(volume_for "$1" "$current")" || fail "volume backup unavailable"
  if [ -e "$current" ] || [ -L "$current" ]; then
    printf 'present\\t%s\\n' "$1" >> "$active/manifest"
    safe_move "$current" "$location/previous/$1"
  elif [ "${'\$'}{2:-system}" = system ]; then
    printf 'absent\\t%s\\n' "$1" >> "$active/manifest"
  fi
}
${systemPaths.map(p=>'backup '+quote(p)).join('\n')}
check_home_bundle() {
  candidate="$prefix/$1"
  parent="$(dirname "$candidate")"
  if [ ! -e "$candidate" ] && [ ! -L "$candidate" ]; then return 0; fi
  safe_dir "$parent" || return 1
  [ "$(/usr/bin/stat -f %d "$parent")" = "$(/usr/bin/stat -f %d "$active")" ] || return 1
}
users_dir=Users
for home in "$prefix/$users_dir"/*; do
  [ -d "$home" ] && [ ! -L "$home" ] || continue
  home_name=${'\$'}{home##*/}
  case "$home_name" in
    *[!A-Za-z0-9._-]*)
      echo "Kirin Hypha installer: left existing user plug-ins untouched: $home" >&2
      continue;;
  esac
  if ! safe_dir "$home" || [ ! -r "$home" ] || [ ! -x "$home" ]; then
    echo "Kirin Hypha installer: left inaccessible user plug-ins untouched: $home" >&2
    continue
  fi
  user="Users/$home_name"
  # An unsupported home is skipped as a whole, before moving any of its plug-ins.
  # Current physical paths on a separate volume are never copied/deleted as fallback.
  home_supported=1
${userPaths.map(p=>'  check_home_bundle "$user"/'+quote(p)+' || home_supported=0').join('\n')}
  if [ "$home_supported" != 1 ]; then
    echo "Kirin Hypha installer: left user plug-ins on an unsupported location untouched: $home" >&2
    continue
  fi
${userPaths.map(p=>'  backup "$user"/'+quote(p)+' user').join('\n')}
done
trap - 0 HUP INT TERM
`;
 const verify=signed?`
    /usr/bin/codesign --verify --deep --strict --all-architectures \\
      -R ${quote('anchor apple generic and certificate leaf[subject.OU] = "'+teamId+'"')} "$bundle" || return 1
`:'';
 const post=common+`
[ -n "$active" ] || fail "no preinstall transaction"
validate_manifest
validate_bundle() {
  bundle="$(current_for "$1")" || return 1
  safe_dir "$(dirname "$bundle")" || return 1
  safe_dir "$bundle" || return 1
  safe_dir "$bundle/Contents" || return 1
  plist="$bundle/Contents/Info.plist"
  [ -f "$plist" ] && [ ! -L "$plist" ] || return 1
  for key in CFBundleVersion CFBundleShortVersionString; do
    [ "$(/usr/libexec/PlistBuddy -c "Print :$key" "$plist")" = ${quote(version)} ] || return 1
  done
${verify}
}
checked=1
${requiredPaths.map(p=>'validate_bundle '+quote(p)+' || checked=0').join('\n')}
if [ "$checked" != 1 ]; then
  restore_previous
  fail "installed bundle verification failed; previous bundles restored"
fi
# Every external receipt must still be on the original volume before cleanup.
# Create a deduplicated owned-hold list inside the transaction before retirement.
: > "$active/holds"
while IFS="$tab" read -r state rel; do
  selected="$(current_for "$rel")" || fail "bundle destination changed before commit"
  location="$(volume_for "$rel" "$selected")" || fail "volume unavailable before commit"
  if [ "$location" != "$active" ]; then
    dev="$(/usr/bin/stat -f %d "$location")" || fail "volume unavailable"
    printf '%s\t%s\n' "$dev" "$location" >> "$active/holds"
  fi
done < "$active/manifest"
sort -u "$active/holds" > "$active/holds-unique"
committed="$base/committed-${'\$'}{active##*/active-}"
safe_move "$active" "$committed"
safe_dir "$committed" || fail "unsafe completed transaction"
failed_cleanup=0
while IFS="$tab" read -r dev hold; do
  [ -n "$hold" ] || continue
  case "$(basename "$hold")" in
    ".kirin-hypha-previous-${'\$'}{active##*/active-}") ;;
    *) failed_cleanup=1; continue;;
  esac
  if owned_hold "$hold" && [ "$(/usr/bin/stat -f %d "$hold")" = "$dev" ]; then
    /bin/rm -rf "$hold" || failed_cleanup=1
  else
    failed_cleanup=1
  fi
done < "$committed/holds-unique"
if [ "$failed_cleanup" = 0 ]; then
  /bin/rm -rf "$committed"
else
  fail "verified installation; some external backups retained; see $committed"
fi
`;
 return {preinstall:pre,postinstall:post};
}
