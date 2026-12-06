#!/bin/sh
# Fetch the pinned BepInEx/Dobby commit and verify the GitHub archive checksum.
# The tag v1.0.5 pointed at this commit when the pin was recorded. A moved tag
# cannot change the bytes that pass the checksum.
set -eu
root=$(CDPATH= cd -- "$(dirname "$0")/../.." && pwd)
dest="$root/tools/android-toolchain/dobby-1.0.5"
url="https://github.com/BepInEx/Dobby/archive/888d971214900374edbca6206fad6ded8a2c1311.tar.gz"
sha=bf1a7b3eb76fe5cca1991f6c2e858ac385ed0a6d5701cdadcda1da203b1cb090
archive=$(mktemp)
trap 'rm -f "$archive"' EXIT
curl -fsSL "$url" -o "$archive"
echo "$sha  $archive" | sha256sum -c -
rm -rf "$dest"
mkdir -p "$dest"
tar -xz --strip-components=1 -C "$dest" -f "$archive"
# v1.0.5 builds example/ unconditionally; it needs DobbyInstrument /
# DobbySymbolResolver which Better Endfield disables.
sed -i '/add_subdirectory(example)/d' "$dest/CMakeLists.txt"
test -f "$dest/CMakeLists.txt"
