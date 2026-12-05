#!/usr/bin/env bash
set -euo pipefail

if [[ "$(uname -m)" != "x86_64" ]]; then
    echo "MiniLauncher AppImage currently supports x86_64 Linux only." >&2
    exit 1
fi

for command in cmake ninja c++ curl; do
    if ! command -v "$command" >/dev/null 2>&1; then
        echo "Missing required command: $command" >&2
        exit 1
    fi
done

project_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
output_directory="$project_root/dist"
work_directory="$(mktemp -d)"
trap 'rm -rf "$work_directory"' EXIT
app_dir="$work_directory/AppDir"
tools_dir="$work_directory/tools"

mkdir -p "$output_directory" "$app_dir/usr/share/applications" \
    "$app_dir/usr/share/icons/hicolor/scalable/apps" "$tools_dir"

cmake -S "$project_root" -B "$work_directory/build" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release
cmake --build "$work_directory/build" --parallel
cmake --install "$work_directory/build" --prefix "$app_dir/usr"

cp "$project_root/packaging/minilauncher.desktop" \
    "$app_dir/usr/share/applications/"
cp "$project_root/assets/minilauncher.svg" \
    "$app_dir/usr/share/icons/hicolor/scalable/apps/"

curl -fsSL \
    -o "$tools_dir/linuxdeploy-x86_64.AppImage" \
    https://github.com/linuxdeploy/linuxdeploy/releases/download/continuous/linuxdeploy-x86_64.AppImage
curl -fsSL \
    -o "$tools_dir/linuxdeploy-plugin-qt-x86_64.AppImage" \
    https://github.com/linuxdeploy/linuxdeploy-plugin-qt/releases/download/continuous/linuxdeploy-plugin-qt-x86_64.AppImage
chmod +x "$tools_dir/linuxdeploy-x86_64.AppImage" \
    "$tools_dir/linuxdeploy-plugin-qt-x86_64.AppImage"

export APPIMAGE_EXTRACT_AND_RUN=1
export PATH="$tools_dir:$PATH"
export LDAI_OUTPUT="$output_directory/MiniLauncher-x86_64.AppImage"

"$tools_dir/linuxdeploy-x86_64.AppImage" \
    --appdir "$app_dir" \
    --executable "$app_dir/usr/bin/MiniLauncher" \
    --desktop-file "$project_root/packaging/minilauncher.desktop" \
    --icon-file "$project_root/assets/minilauncher.svg" \
    --plugin qt \
    --output appimage

if [[ ! -s "$LDAI_OUTPUT" ]]; then
    echo "AppImage was not created at $LDAI_OUTPUT" >&2
    exit 1
fi

echo "Created: $LDAI_OUTPUT"
