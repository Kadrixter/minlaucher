# Building installers

The `Package installers` GitHub Actions workflow builds both distribution files:

- Windows: `MiniLauncher-Setup.exe` (64-bit Inno Setup installer)
- Linux: `MiniLauncher-x86_64.AppImage`

Run the workflow with **Actions → Package installers → Run workflow**, or push a
version tag such as `v1.0.0`. The files are uploaded as separate workflow
artifacts.

For a local Windows build, build and install the project to `dist/windows` with
CMake, then compile `packaging/MiniLauncher.iss` with Inno Setup 6.

## Build the Linux AppImage locally

On an x86_64 Ubuntu or Debian computer, install the build dependencies:

```bash
sudo apt update
sudo apt install --yes build-essential cmake ninja-build qt6-base-dev libqt6svg6-dev libgl1-mesa-dev curl file
```

Clone or copy this project to that computer, open a terminal in its project
directory, and run:

```bash
bash packaging/build-appimage.sh
```

The finished `MiniLauncher-x86_64.AppImage` will be saved in the `dist`
directory. You can launch it with:

```bash
chmod +x dist/MiniLauncher-x86_64.AppImage
./dist/MiniLauncher-x86_64.AppImage
```

The build script downloads the Linux packaging tools and bundles the Qt runtime
libraries. It needs an internet connection and currently creates x86_64
AppImages only.
