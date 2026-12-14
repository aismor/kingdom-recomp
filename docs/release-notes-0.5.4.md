# 0.5.4

Kingdom Recomp 0.5.4 focuses on a new web-based setup experience, a clearer in-game settings menu, Linux development installs through Podman, and safer handling of game inputs and Python toolchains on every platform.

## Setup window (Windows and Linux AppImage)

- **Web installer** (`installer/webview_app.py`, `installer/web/`): the default window is now a modern HTML/CSS/JS front end drawn with **pywebview** (WebView2 on Windows, WebKitGTK where available). Logic stays in `installer/guilogic.py`; the Tk UI (`installer/gui.py`) remains as a fallback when the web engine is missing or `TOTK_INSTALLER_UI=tk` is set.
- **Launch screen**: after a successful install, open directly on **Play**, **Update game**, or **Update setup** when GitHub has a newer installer (`installer/kingdom_update.py`).
- **Setup self-update**: download and apply a newer Windows zip or Linux AppImage from GitHub Releases using `kingdom-windows.txt` / `kingdom-linux.txt` manifests (`tools/release_parts.py`). Repository checkouts link to the release page instead of replacing themselves.
- **Community cheats in the setup**: search GitHub for Atmosphere cheat packs matching the installed game version and install them into `mods/` before or after the build (`tools/cheats_fetch.py`, strings in all installer languages).
- **File dialogs**: corrected filters for base game, update, and `prod.keys` browse buttons in the web UI.
- **Open folder**: works from the containerized Linux dev setup via a host FIFO (`KINGDOM_OPEN_FIFO` in `kingdom-setup.sh`).
- **Release entry points** updated to start the web installer: `TotK-Setup.exe` (`installer/launcher/launcher.c`) and Linux `AppRun` (`tools/make_release_linux.py`).

## Linux development installs (`./kingdom-setup.sh`)

- **Podman workflow** (`kingdom-setup.sh`, `tools/linux/Containerfile`): Clang, Ninja, Python 3.14 with installer packages (including **numpy**, **lz4**, **cryptography**, **pywebview**), .NET for the shader translator, and WebKitGTK for the window—without installing the full toolchain on the host.
- **Host GPU steps**: CPU/Vulkan check and `totk --prepare-shaders` still run on the host; the repo is bind-mounted so installs use your current sources.
- **Optional image** `build/setup/kingdom-setup.image` for offline reuse after the first build.

## Installer reliability (Linux and Windows)

- **Dev-mode Python selection** (`installer/layout.py`): install steps (`lift`, `compile`, extract tools) use the first interpreter that can import **numpy**, **lz4**, and **cryptography**—embeddable Python when built, the kingdom container venv (`/opt/venv`), or `.venv`—instead of always using the system `python3`.
- **Early check** (`check.tool_python`): fails at the start of the install with a clear message if the toolchain Python is wrong, instead of failing minutes later during **lift** with `ModuleNotFoundError: numpy`.
- **Combined XCI**: a single XCI that contains both base and update can be split automatically during the check step (`tools/extract.py`, `installer/steps.py`); regression coverage in `tests/installer_inputs_test.py`.
- **NSZ/XCZ and path handling**: continued hardening of input routing into the check and extract steps (same test suite).

## In-game menu (F1)

- **New layout**: side **page rail** with eight sections (Screen, Game, Sound, Controls, Amiibo, Advanced, Mods, Cheats), bottom action bar, and contextual hints in all supported menu languages.
- **Visual theme** (`runtime/ui/theme.cpp`, `theme.h`): obsidian surfaces, gold primary actions, Sheikah-teal focus ring; cards and detail strips for option rows (`runtime/ui/option_rows.cpp`).
- **Controls**: pill toggles, cycle rows, sliders, and re-styled key binding rows consistent with the new theme.

## CI and release tooling

- **GitHub Actions** (`.github/workflows/installer.yml`): installer regression tests on Ubuntu with Python 3.14 (CLI, Tk GUI, inputs, updates, RecompLauncher, `kingdom-setup.sh` syntax).
- **Publishing guide** ([docs/release.md](release.md)): Windows zip, Linux AppImage, kingdom manifest files, and `gh release create` workflow.
- **Version** bumped to **0.5.4** in the repository root `VERSION` file.

## Upgrade notes

- **Linux from a git checkout**: use `./kingdom-setup.sh` rather than `python3 -m installer.webview_app` on the host, unless your Python has `tools/requirements-installer.txt` installed.
- **Game files**: choose **separate** base and update NSP files, or one **combined XCI** on the base field only; pointing base and update at the same NSP still fails the check.
- **Menu changes** appear only in a `totk` binary built after updating to this setup; reinstall or update the game folder with 0.5.4 when you want the new F1 layout.