# Publishing a release

Releases ship the **installer and toolchain only** (no game data). The version in the root `VERSION` file is the one
players see, with the `-aismor` suffix (for example `0.3.3-aismor`); `tools/make_release.py` and
`tools/make_release_linux.py` append the git commit when they write the release folder's `VERSION`
(`0.3.3-aismor+abc1234`).

## Before you tag

1. Bump `VERSION` (one line) on the commit you intend to ship.
2. Add the player-facing notes as `docs/releases/v<VERSION>.md` (`docs/releases/v0.3.3-aismor.md`): the release
   workflow publishes that file as the release body and fails without it.
3. Run `python tools/check_content.py --staged` on any commit you push.
4. After any `runtime/` change, build the release runtime library with the packaged Windows/LLVM-MinGW toolchain
   (`tools/build_game.py --make-runtime-lib`, the path `tools/make_release.py` uses) in addition to the Linux build.
5. **Installer regression** (Linux CI parity): Python 3.14, `pip install -r tools/requirements-installer.txt`, then the
   tests in [`.github/workflows/installer.yml`](../.github/workflows/installer.yml).

## Publishing

Push the tag `v<VERSION>`:

```bash
git tag -a v0.3.3-aismor -m "Version 0.3.3-aismor"
git push origin v0.3.3-aismor
```

[`.github/workflows/release.yml`](../.github/workflows/release.yml) checks that the tag matches `VERSION`, builds
`Kingdom-Setup-<version>-windows.zip` and `Kingdom-Setup-<version>-x86_64.AppImage`, writes the update lists
`kingdom-windows.txt` and `kingdom-linux.txt` (`tools/release_parts.py`) and publishes all four files as the tag's
GitHub release, titled `Kingdom Recomp <version>`.

## Local builds

Windows, with Python 3.14 (`.venv-py314`):

```text
.venv-py314\Scripts\python tools\make_release.py --out build\release\Kingdom-Setup ^
    --zip build\release\Kingdom-Setup-0.3.3-aismor-windows.zip
```

Linux, with `.venv` (3.12+) and Pillow:

```text
.venv/bin/python tools/make_release_linux.py --out build/release/Kingdom-Setup-linux \
    --appimage build/release/Kingdom-Setup-0.3.3-aismor-x86_64.AppImage
```

Both take `--prove` for a full link check of the release folder.

## Update lists and the in-game updater

The setup (`installer/kingdom_update.py`) reads `kingdom-windows.txt` and `kingdom-linux.txt` from the release assets;
the names in the lists must match the uploaded files exactly. To write them by hand into the folder holding the zip and
the AppImage:

```text
python tools/release_parts.py --tag v0.3.3-aismor dist
```

The in-game updater (`installer/updates.py`) reads the releases of `aismor/kingdom-recomp` and expects the same
`Kingdom-Setup-<version>-windows.zip` and `Kingdom-Setup-<version>-x86_64.AppImage` names.

## Development container image (optional)

`./kingdom-setup.sh` rebuilds `build/setup/kingdom-setup.image` when `tools/linux/Containerfile` or
`tools/requirements-installer.txt` changes. Players who use the AppImage do not need Podman.
