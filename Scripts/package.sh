#!/bin/bash
# Signs the built plug-ins, zips them, then unzips them again and checks the signatures.
# Usage: Scripts/package.sh [build folder] [output folder]
#
# JUCE adds moduleinfo.json to the VST3 after signing it, and leaves the AU bundle
# without a full signature, so both have to be signed here, last.
# Set SIGN_ID to a "Developer ID Application: ..." identity to sign with a certificate.
set -euo pipefail
BUILD="${1:-build}"
OUT="${2:-dist}"
ID="${SIGN_ID:--}"
REL="$BUILD/SlewRate_artefacts/Release"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
mkdir -p "$OUT" "$TMP/in" "$TMP/out"

OPTS=(--force --deep --sign "$ID")
[ "$ID" = "-" ] || OPTS+=(--options runtime --timestamp)

pack() # bundle, zip name
{
    local name; name="$(basename "$1")"
    ditto "$1" "$TMP/in/$name"
    xattr -cr "$TMP/in/$name"
    codesign "${OPTS[@]}" "$TMP/in/$name"
    rm -f "$OUT/$2"
    ditto -c -k --keepParent "$TMP/in/$name" "$OUT/$2"
    ditto -x -k "$OUT/$2" "$TMP/out"
    codesign --verify --deep --strict --verbose=2 "$TMP/out/$name"
}

pack "$REL/VST3/Slew Rate.vst3" Slew-Rate-VST3-macOS.zip
pack "$REL/AU/Slew Rate.component" Slew-Rate-AU-macOS.zip
echo "Signatures OK"
