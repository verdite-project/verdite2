#!/bin/sh
# Prints the version a build here calls itself, MAJOR.MINOR.PATCH. The tag is the version:
# VERDITE_VERSION when set (release.yml hands over the tag it was pushed for), else the newest
# vMAJOR.MINOR.PATCH tag HEAD contains, else 0.0.0. The rolling `decomp-preview` tag is no version.
set -eu
root="$(cd "$(dirname "$0")/.." && pwd)"
version="${VERDITE_VERSION:-}"
version="${version#v}"
if [ -z "$version" ]; then
    version="$( { git -C "$root" tag --merged HEAD --list 'v*' --sort=-v:refname 2>/dev/null || true; } \
        | sed -nE '/^v[0-9]+\.[0-9]+\.[0-9]+$/{s/^v//p;q;}')"
fi
version="${version:-0.0.0}"
echo "$version" | grep -Eq '^[0-9]+\.[0-9]+\.[0-9]+$' || { echo "not MAJOR.MINOR.PATCH: $version" >&2; exit 1; }
echo "$version"
