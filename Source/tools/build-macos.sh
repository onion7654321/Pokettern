#!/bin/bash
set -euo pipefail

if [[ "$(uname -s)" != Darwin ]]; then
    printf '%s\n' 'This build requires macOS with Xcode Command Line Tools.' >&2
    exit 1
fi
command -v cmake >/dev/null || { printf '%s\n' 'Install CMake before running this script.' >&2; exit 1; }
xcrun --sdk macosx --show-sdk-path >/dev/null
source_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
build_dir="${1:-"$source_dir/build-macos"}"
mkdir -p "$build_dir"
build_dir="$(cd "$build_dir" && pwd)"
architecture="${POCKET_MACOS_ARCHITECTURES:-arm64;x86_64}"
version="$(sed -nE 's/^project\(PocketPattern VERSION ([0-9.]+) .*/\1/p' "$source_dir/CMakeLists.txt")"
[[ -n "$version" ]]
if [[ ! -f "$build_dir/vendor/JUCE-8.0.8/CMakeLists.txt" ]]; then
    mkdir -p "$build_dir/vendor"
    tar -xf "$source_dir/JUCE-8.0.8.tar.gz" -C "$build_dir/vendor"
fi
cmake -S "$source_dir" -B "$build_dir/build" \
    -DJUCE_DIR="$build_dir/vendor/JUCE-8.0.8" -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_OSX_DEPLOYMENT_TARGET=11.0 "-DCMAKE_OSX_ARCHITECTURES=$architecture"
cmake --build "$build_dir/build" --config Release --parallel 3
app="$build_dir/build/PocketPattern.app"
if [[ ! -d "$app" ]]; then app="$build_dir/build/Release/PocketPattern.app"; fi
exe="$app/Contents/MacOS/PocketPattern"
test -x "$exe"
plist="$app/Contents/Info.plist"
plutil -lint "$plist"
test "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleShortVersionString' "$plist")" = "$version"
test -n "$(/usr/libexec/PlistBuddy -c 'Print :NSMicrophoneUsageDescription' "$plist")"
IFS=';' read -r -a architectures <<< "$architecture"
lipo -verify_arch "${architectures[@]}" "$exe"
codesign --force --sign - "$app"
codesign --verify --strict "$app"
stage="$(mktemp -d "$build_dir/dmg.XXXXXX")"
trap 'rm -rf "$stage"' EXIT
ditto "$app" "$stage/Pocket Pattern.app"
ln -s /Applications "$stage/Applications"
cp "$source_dir/COPYING" "$source_dir/JUCE-LICENSE.md" "$source_dir/assets/Lexend-OFL.txt" "$stage/"
if [[ -f "$source_dir/../QUICK-START.md" ]]; then cp "$source_dir/../QUICK-START.md" "$stage/"; fi
label=macOS
if [[ "$architecture" == 'arm64;x86_64' ]]; then label=macOS-Universal; else label="macOS-$architecture"; fi
image="$build_dir/PocketPattern-$version-$label.dmg"
hdiutil create -ov -volname "Pocket Pattern $version" -srcfolder "$stage" -format UDZO "$image"
hdiutil verify "$image"
printf '%s\n' "$image"
