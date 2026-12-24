# Minlaucher

<img src="assets/icon-preview.png" width="96" alt="Minlaucher icon">

Your world. Your rules.

Minlaucher is a lightweight Minecraft: Java Edition launcher with Fabric support. Pick a version, optionally enable Fabric, set how much RAM the game gets, and launch. No ads, no telemetry.

## Features

- **Microsoft account sign-in** using the official Microsoft / Xbox / Minecraft Services authentication flow (public client, no client secret, passwords are never seen or stored)
- **Offline mode** with a custom nickname, for local testing
- **Version selection** with any Minecraft version and a button to refresh the version list
- **Fabric support** enabled with a single checkbox
- **RAM allocation slider** with a safe limit calculated from the system's total and currently available memory
- **Clean dark interface** with a minimal, distraction-free layout and chunky "press-in" buttons
- **Quick launch**: once a setup has been fully verified, launches within the next 24 h only check that the files exist and start the game right away (full check: once a day, after a crash, after changing settings, or Shift+click on Play)
- **Automatic Java install**: if the Java version required by the selected Minecraft is missing, the official Mojang runtime is downloaded in the background (with a progress bar) into the game folder, no admin needed
- **Performance tuning**: ZGC / tuned G1 picked for the Java version, fixed heap size, compact object headers on Java 25, above-normal process priority and the high-performance GPU preference on Windows
- **Modrinth modpacks (.mrpack)** with tracked files, so a new pack version replaces old mod files instead of duplicating them
- **Add mods from file**: copies `.jar` mods into the `mods` folder and whitelists them, so pack and performance-mod updates never remove or overwrite them
- **No pop-ups for skipped mods**: mods without a build for the selected version are skipped quietly and summarised in the status bar
- **Automatic updates** from GitHub Releases: checked in the background on start and every 3 hours; a new version is downloaded, installed silently and the launcher restarts on its own (waits until the game is closed)
- **UTF-8 game log**, so chat in other languages (e.g. Polish characters) stays readable

**Download:** [MiniLauncher-Setup.exe](https://github.com/Kadrixter/minlaucher/releases/latest/download/MiniLauncher-Setup.exe) (Windows, installs per user, no admin needed)

`tools/make_icon.py` regenerates the dragon egg icon (SVG + ICO).

`tools/build_pack.py` rebuilds a `.mrpack` (remove / add / pin mods, refresh bundled configs) using the Modrinth API.

## Disclaimer

Minlaucher is an unofficial, community-made launcher. It is not affiliated with, endorsed by, or associated with Mojang Studios or Microsoft. Minecraft is a trademark of Mojang Synergies AB.
