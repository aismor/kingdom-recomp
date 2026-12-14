# Publishing a release

Releases ship the **installer and toolchain only** (no game data). The version in the root `VERSION` file is the semver
players see; `tools/make_release.py` and `tools/make_release_linux.py` append the git commit when they write the
release folder's `VERSION` (for example `0.5.4+abc1234`).

`main` moves at a release; day-to-day work merges into `dev` first ([CONTRIBUTING.md](../CONTRIBUTING.md)).

## Before you build

1. Merge the release branch into `dev`, then `dev` into `main` (or tag from the commit you intend to ship).
2. Bump `VERSION` on that branch (one line, plain semver).
3. Run `python tools/check_content.py --staged` on any commit you push.
4. **Prerequisites** (once per machine):
   - Extracted and lifted game tree: `generated/v121` or `generated/v143`, and `build/extracted/<version>/` for `--prove`.
   - `build/xlate/totk_xlate` built (`python tools/build_xlate.py` in the Linux container or on Windows).
   - PGO profiles in `build/pgo/` when you want optimized installs (`docs/pgo.md`); `make_release` warns when they are
     missing or stale.
5. **Installer regression** (Linux CI parity): Python 3.14, `pip install -r tools/requirements-installer.txt`, then the
   tests in [`.github/workflows/installer.yml`](../.github/workflows/installer.yml).

## Windows release folder

On Windows, with Python 3.14 (`.venv-py314`) and MSYS2 UCRT64 for any local prove step:

```text
.venv-py314\Scripts\python tools\make_release.py --out build\release\TotK-Setup ^
    --zip build\release\TotK-Setup-0.5.4-windows.zip
```

Optional full link check after the folder exists:

```text
.venv-py314\Scripts\python tools\make_release.py --out build\release\TotK-Setup --prove
```

The zip root is one folder named like the zip (`TotK-Setup-0.5.4-windows/...`). Publish the zip as
`TotK-Setup-<version>-windows.zip` on GitHub Releases.

## Linux AppImage

On Linux, with `.venv` (3.12+) for `make_release_linux` and Pillow, and network for first-time downloads:

```text
.venv/bin/python tools/make_release_linux.py --out build/release/TotK-Setup-linux \
    --appimage build/release/TotK-Setup-0.5.4-x86_64.AppImage
```

Optional:

```text
.venv/bin/python tools/make_release_linux.py --out build/release/TotK-Setup-linux --prove
```

Ship `TotK-Setup-<version>-x86_64.AppImage`. Many README links still use the unversioned name
`TotK-Setup-x86_64.AppImage`; you may attach a second asset that is a copy of the same file under that name.

## Development container image (optional)

`./kingdom-setup.sh` rebuilds `build/setup/kingdom-setup.image` when `tools/linux/Containerfile` or
`tools/requirements-installer.txt` changes. After altering installer Python dependencies, rebuild and attach the image
to the release only if you distribute it; players who use the AppImage do not need Podman.

## Kingdom setup self-update lists

The web installer (`installer/kingdom_update.py`) reads **`kingdom-windows.txt`** and **`kingdom-linux.txt`** from the
release assets. Generate them from the files you will upload:

```text
python tools/release_parts.py --tag v0.5.4 \
    --windows build/release/TotK-Setup-0.5.4-windows.zip \
    --linux build/release/TotK-Setup-0.5.4-x86_64.AppImage
```

Verify:

```text
python tools/release_parts.py --tag v0.5.4 --out build/release --verify
```

Upload both `.txt` files next to the zip and AppImage on the GitHub release. Asset file names in the lists must match
the uploaded names exactly.

## GitHub release

1. Create an annotated tag on `main` at the release commit: `git tag -a v0.5.4 -m "Version 0.5.4"`.
2. Push the tag: `git push origin v0.5.4`.
3. Create the release with `gh`. Player-facing notes for 0.5.4 live in
   [release-notes-0.5.4.md](release-notes-0.5.4.md); edit that file for each release and pass it to `--notes-file`:

```bash
gh release create v0.5.4 \
  build/release/TotK-Setup-0.5.4-windows.zip \
  build/release/TotK-Setup-0.5.4-x86_64.AppImage \
  build/release/kingdom-windows.txt \
  build/release/kingdom-linux.txt \
  --title "0.5.4" \
  --notes-file docs/release-notes-0.5.4.md
```

4. The **in-game** updater (`installer/updates.py`) uses the same GitHub repo and expects assets named like
   `TotK-Setup-<version>-windows.zip` and `TotK-Setup-<version>-x86_64.AppImage` (and optional `-pgo` AppImage). Keep
   naming consistent across kingdom lists, release uploads, and README.

## Version-only commit

Release tags in this repository often include a commit that only changes `VERSION`, for example `Version 0.5.4`, after the
feature work is already on `main`. Build the release artifacts from that tag so the embedded commit in `VERSION` matches
the tag.