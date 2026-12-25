#!/bin/sh
# Builds HighGround's AppImage from a Windows build.
#
#   sh packaging/linux/build-appimage.sh <folder with swrots.exe and core.dll> <version> [<output folder>]
#
# The AppImage holds the Windows program, the script that starts it through Proton or Wine (AppRun) and
# umu-launcher, which fetches Proton. Runs on x86-64 Linux with curl; the two tools it downloads are
# fixed versions, checked against their SHA-256.
set -eu

UMU_VERSION=1.4.4
UMU_SHA256=eb590691841f7fad3fc3ad8fd5db4ccb87849fe7948e62b28ece7a4ee48cc851
APPIMAGETOOL_VERSION=1.9.1
APPIMAGETOOL_SHA256=ed4ce84f0d9caff66f50bcca6ff6f35aae54ce8135408b3fa33abfc3cb384eb0

if [ $# -lt 2 ]; then
    echo "usage: $0 <folder with swrots.exe and core.dll> <version> [<output folder>]" >&2
    exit 2
fi
windows=$(readlink -f "$1")
version=$2
mkdir -p "${3:-.}"
output=$(readlink -f "${3:-.}")
source=$(dirname "$(readlink -f "$0")")
repo=$(readlink -f "$source/../..")

for file in swrots.exe core.dll; do
    if [ ! -f "$windows/$file" ]; then
        echo "$windows/$file is missing" >&2
        exit 1
    fi
done

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

# download <address> <SHA-256> <file>
download()
{
    curl --fail --silent --show-error --location --retry 3 --output "$3" "$1"
    echo "$2  $3" | sha256sum --check --quiet
}

app=$work/HighGround.AppDir
mkdir -p "$app/usr/share/highground" "$app/usr/lib/umu"
cp "$source/AppRun" "$source/highground.desktop" "$source/highground.svg" "$app/"
chmod 755 "$app/AppRun"
ln -s highground.svg "$app/.DirIcon"
cp "$windows/swrots.exe" "$windows/core.dll" "$app/usr/share/highground/"
cp "$repo/LICENSE" "$repo/THIRD_PARTY_NOTICES.md" "$app/usr/share/highground/"

download "https://github.com/Open-Wine-Components/umu-launcher/releases/download/$UMU_VERSION/umu-launcher-$UMU_VERSION-zipapp.tar" \
    "$UMU_SHA256" "$work/umu.tar"
tar -xOf "$work/umu.tar" umu/umu-run > "$app/usr/lib/umu/umu-run"
chmod 755 "$app/usr/lib/umu/umu-run"

download "https://github.com/AppImage/appimagetool/releases/download/$APPIMAGETOOL_VERSION/appimagetool-x86_64.AppImage" \
    "$APPIMAGETOOL_SHA256" "$work/appimagetool"
chmod 755 "$work/appimagetool"

# The AppDir has no Linux program for appimagetool to read the architecture from. Unpacking itself
# instead of mounting, appimagetool needs no FUSE (containers, CI).
target=$output/HighGround-$version-x86_64.AppImage
ARCH=x86_64 VERSION=$version "$work/appimagetool" --appimage-extract-and-run "$app" "$target"
chmod 755 "$target"
echo "$target"
