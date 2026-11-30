#!/bin/sh
set -eu

if [ "$#" -ne 1 ]; then
    echo "Expected one AU or VST3 bundle" >&2
    exit 2
fi
bundle=$1
case "$bundle" in
    *.component|*.vst3) ;;
    *) echo "Expected an AU or VST3 bundle" >&2; exit 2 ;;
esac

# The plist is now final for the local build. Distribution signs these bundles again later.
helper="$bundle/Contents/Helpers/KirinReferenceDeviceReader"
if [ -L "$helper" ]; then
    echo "Refusing to sign a symlinked Reference device reader" >&2
    exit 2
fi
if [ -f "$helper" ]; then
    /usr/bin/codesign --force --sign - "$helper"
fi
/usr/bin/codesign --force --sign - "$bundle"
/usr/bin/codesign --verify --strict "$bundle"
