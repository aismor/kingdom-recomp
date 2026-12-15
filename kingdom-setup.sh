#!/usr/bin/env bash
# Kingdom Recomp installer for Linux: opens the installer window (installer/webview_app.py) in a podman container that holds
# the whole toolchain (tools/linux/Containerfile), so the host needs only podman, a Vulkan driver and the libraries
# totk links (SDL3, libvpx, opus, zstd).
#
# The host check (installer/hostcheck.c) and the shader translation (totk --prepare-shaders) need the GPU, which the
# container does not see: this script runs both on the host, before and after the window.
#
# Usage: ./kingdom-setup.sh                    (from the repository checkout)
#        ./kingdom-setup.sh --launch <folder>  (the launch screen of an install: Play, or Update when one is due)
set -euo pipefail

ROOT=$(cd "$(dirname "$(readlink -f "${BASH_SOURCE[0]}")")" && pwd -P)
SETUP="$ROOT/build/setup"
MNG_URL=https://github.com/ly05010419/MacNativeGames.git
MNG_COMMIT=b75be8cfa704df3701e86130c8ced268e79d6b11   # tools/make_release.py MNG_COMMIT
HACTOOL_COMMIT=1d64a83450e025622f3468c28fc4164dad2c5ef6   # docs/linux.en.md "hactool"

say() { printf '\033[1m[kingdom-setup]\033[0m %s\n' "$*"; }
die() { printf '\033[1;31m[kingdom-setup]\033[0m %s\n' "$*" >&2; exit 1; }

command -v podman >/dev/null || die "podman not found. Fedora: sudo dnf install podman; Ubuntu/Debian: sudo apt install podman"
mkdir -p "$SETUP"

# ---- container image: rebuilt when its recipe or the installer's Python packages change. The image is also saved to
# build/setup/kingdom-setup.image, so a later run without the image (another podman store, offline) loads it instead.
TAG=$(cat "$ROOT/tools/linux/Containerfile" "$ROOT/tools/requirements-installer.txt" | sha256sum | cut -c1-12)
IMAGE="localhost/kingdom-setup:$TAG"
ARCHIVE="$SETUP/kingdom-setup.image"
META="$SETUP/.image"
if ! podman image exists "$IMAGE" && [[ -f "$ARCHIVE" && "$(cat "$META" 2>/dev/null)" == "$IMAGE" ]]; then
    say "loading the setup container from $ARCHIVE ..."
    podman load -i "$ARCHIVE"
fi
if ! podman image exists "$IMAGE"; then
    say "building the container image (first run only, a few minutes)..."
    podman build -t "$IMAGE" -f "$ROOT/tools/linux/Containerfile" "$ROOT/tools"
    say "saving $ARCHIVE (reuse with: podman load -i $ARCHIVE)"
    podman save -o "$ARCHIVE" "$IMAGE"
    printf '%s\n' "$IMAGE" > "$META"
fi

# Paths the window may pick (game files, install folder) are mounted at the same place, so the paths totk.exe has
# built in (exefs, romfs, profile) are the same on the host.
MOUNTS=(-v "$ROOT:$ROOT")
for dir in "$HOME" /run/media /media /mnt; do
    if [[ -d "$dir" && "$dir" != "$ROOT" ]]; then MOUNTS+=(-v "$dir:$dir"); fi
done
# Fedora Atomic and others: /home links to /var/home, so the home has two names; both must name it in the container.
ALIAS="/home/$(id -un)"
if [[ "$ALIAS" != "$HOME" && "$(readlink -f "$ALIAS" 2>/dev/null)" == "$(readlink -f "$HOME")" ]]; then
    MOUNTS+=(-v "$HOME:$ALIAS")
fi
REAL_HOME=$(readlink -f "$HOME")
if [[ "$REAL_HOME" != "$HOME" ]]; then
    MOUNTS+=(-v "$REAL_HOME:$REAL_HOME")
fi

box() {   # box [podman run options] -- command...
    local opts=()
    while [[ $# -gt 0 && "$1" != "--" ]]; do opts+=("$1"); shift; done
    shift
    podman run --rm --userns=keep-id --security-opt label=disable "${MOUNTS[@]}" -e HOME="$HOME" -w "$ROOT" \
        "${opts[@]}" "$IMAGE" "$@"
}

# The install compiles inside the setup container and links its libvpx. The host may ship a newer libvpx with another
# soname (Fedora 45: libvpx.so.12 while the container has libvpx.so.9): the container's copy then goes beside totk.
bundle_container_libs() {
    local dest="$1" missing
    [[ -x "$dest/totk" ]] || return 0
    if ! ldd "$dest/totk" 2>/dev/null | grep -q 'libvpx.so.9 => not found'; then
        return 0
    fi
    say "copying libvpx from the setup container next to totk (host libvpx uses a newer soname)..."
    box -- bash -euc 'cp -L /usr/lib64/libvpx.so.9* "$1/"' _ "$dest"
    if command -v patchelf >/dev/null; then
        patchelf --set-rpath '$ORIGIN' "$dest/totk" 2>/dev/null || true
    fi
    missing=$(ldd "$dest/totk" 2>/dev/null | awk '/not found/ {print $1}')
    if [[ -n "$missing" ]]; then
        [[ ":$missing:" != *:libvpx.so.9:* ]] || say "run: LD_LIBRARY_PATH=\"$dest\" $dest/totk"
        return 1
    fi
    return 0
}

# ---- host check: CPU (x86-64-v2 or v3), a Vulkan 1.3 device and the libraries totk links, probed on the host
say "checking CPU and Vulkan..."
box -- clang -O1 installer/hostcheck.c -ldl -o "$SETUP/hostcheck"
HOST_JSON=$("$SETUP/hostcheck") || die "the host check failed to run"
python3 - "$HOST_JSON" <<'EOF' || exit 1
import ctypes, ctypes.util, json, sys
h = json.loads(sys.argv[1])
fail = None
if not h['x86_64_v2']:
    fail = 'the CPU lacks x86-64-v2 (SSE4.2)'
elif not h['loader']:
    fail = 'no Vulkan loader (libvulkan.so.1): install your GPU driver and vulkan-loader'
elif not h['devices']:
    fail = 'no Vulkan device: check the GPU driver'
elif not any(tuple(d['api'][:2]) >= (1, 3) for d in h['devices']):
    fail = 'no Vulkan 1.3 device: ' + ', '.join(f"{d['name']} ({d['api'][0]}.{d['api'][1]})" for d in h['devices'])
if fail:
    sys.exit(f'[kingdom-setup] {fail}')
print('[kingdom-setup] ' + ', '.join(f"{d['name']} (Vulkan {d['api'][0]}.{d['api'][1]})" for d in h['devices']))
for library in ('SDL3', 'opus', 'vpx', 'zstd'):
    path = ctypes.util.find_library(library)
    try:
        if not path:
            raise OSError('library not found')
        ctypes.CDLL(path)
    except OSError as e:
        sys.exit(f'[kingdom-setup] Install the host runtime library {library} before building: {e}')
EOF
# v3 is the faster build; v2 runs on CPUs without AVX2/FMA (installer/steps.py Check.check_host reads it)
HOST_CPU=$(python3 -c 'import json,sys; print("v3" if json.loads(sys.argv[1])["x86_64_v3"] else "v2")' "$HOST_JSON")

# ---- what the installer steps run, built once in the container (installer/layout.py, Linux dev layout)
if [[ ! -x "$ROOT/toolchain/hactool/hactool" ]]; then
    say "building hactool..."
    box -- bash -euc '
        SRC=toolchain/src/hactool OUT=toolchain/hactool
        mkdir -p "$SRC" "$OUT"
        git -C "$SRC" init -q
        git -C "$SRC" remote add origin https://github.com/SciresM/hactool.git 2>/dev/null || true
        git -C "$SRC" fetch -q --depth 1 origin "$1"
        git -C "$SRC" checkout -q -f FETCH_HEAD
        git -C "$SRC" apply --whitespace=nowarn "$PWD/tools/hactool/portable.patch"
        make -C "$SRC" CC=gcc EXEEXT= LDFLAGS="-lmbedtls -lmbedx509 -lmbedcrypto"
        install -m755 "$SRC/hactool" "$OUT/hactool"
        cp "$SRC/LICENSE" "$OUT/"' _ "$HACTOOL_COMMIT"
fi
# Rebuilt when its sources change too (tools/build_xlate.py identity): the install's shader cache keys follow it.
XLATE_ID=$(box -- python -c 'import sys; sys.path.insert(0, "tools"); import build_xlate; print(build_xlate.identity())')
if [[ ! -x "$ROOT/build/xlate/totk_xlate" || "$(cat "$ROOT/build/xlate/totk_xlate.id" 2>/dev/null)" != "$XLATE_ID" ]]; then
    say "building the shader translator (after a change to it only, several minutes)..."
    box -- python tools/build_xlate.py
fi
if [[ ! -f "$ROOT/build/shader_list.tsv" ]]; then
    say "fetching the shader list (MacNativeGames)..."
    box -- bash -euc '
        REPO=build/MacNativeGames-history
        [[ -d "$REPO/.git" ]] || git clone -q --filter=blob:none --no-checkout "$1" "$REPO"
        git -C "$REPO" fetch -q origin
        python -c "import sys; sys.path.insert(0, \"tools\"); import shader_list; \
sys.stdout.write(shader_list.history(sys.argv[1], sys.argv[2]))" "$REPO" "$2" > build/shader_list.tsv.tmp
        mv build/shader_list.tsv.tmp build/shader_list.tsv' _ "$MNG_URL" "$MNG_COMMIT"
fi

# ---- the window
DISPLAY_OPTS=()
[[ -n "${DISPLAY:-}" ]] || die "no DISPLAY: run this from a desktop session (X11 or Wayland with XWayland)"
DISPLAY_OPTS+=(-e DISPLAY="$DISPLAY")
if [[ -d /tmp/.X11-unix ]]; then DISPLAY_OPTS+=(-v /tmp/.X11-unix:/tmp/.X11-unix); fi
if [[ -n "${XAUTHORITY:-}" && -f "$XAUTHORITY" ]]; then
    DISPLAY_OPTS+=(-v "$XAUTHORITY:$XAUTHORITY:ro" -e XAUTHORITY="$XAUTHORITY")
fi
for var in LANG LC_ALL LC_MESSAGES; do
    if [[ -n "${!var:-}" ]]; then DISPLAY_OPTS+=(-e "$var=${!var}"); fi
done
# The cheat search (tools/cheats_fetch.py) takes an optional GitHub token: passed by name, so its value never shows in
# the podman command line.
if [[ -n "${GITHUB_TOKEN:-}" ]]; then DISPLAY_OPTS+=(-e GITHUB_TOKEN); fi
# WebKitGTK inside the container: its bubblewrap sandbox cannot start in a rootless container (the container is the
# sandbox here) and its GPU compositing has no GPU device, so the page stays blank without these two.
DISPLAY_OPTS+=(-e WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS=1 -e WEBKIT_DISABLE_COMPOSITING_MODE=1 -e GDK_BACKEND=x11)
[[ -n "${KINGDOM_NO_UPDATE_CHECK:-}" ]] && DISPLAY_OPTS+=(-e KINGDOM_NO_UPDATE_CHECK)
[[ -n "${TOTK_INSTALLER_UI:-}" ]] && DISPLAY_OPTS+=(-e TOTK_INSTALLER_UI)

PENDING="$SETUP/pending-shaders"
: > "$PENDING"
# "Open folder" and the release page link in the window: the container has no file manager or browser, so the host
# opens what the window writes here (a folder or an https link, installer/webview_app.py open_path).
OPEN_FIFO="$SETUP/open-folder"
rm -f "$OPEN_FIFO" && mkfifo "$OPEN_FIFO"
( while read -r target < "$OPEN_FIFO"; do
    if [[ -d "$target" || "$target" == https://* ]]; then xdg-open "$target" >/dev/null 2>&1 & fi
done ) &
OPENER=$!
trap 'kill "$OPENER" 2>/dev/null || true; rm -f "$OPEN_FIFO"' EXIT
say "opening the installer window..."
box "${DISPLAY_OPTS[@]}" -e KINGDOM_HOST_CHECKED=1 -e KINGDOM_HOST_CPU="$HOST_CPU" \
    -e KINGDOM_PENDING_SHADERS="$PENDING" -e KINGDOM_OPEN_FIFO="$OPEN_FIFO" -e XDG_CACHE_HOME="$SETUP/cache" \
    -- python -m installer.webview_app "$@" || true
kill "$OPENER" 2>/dev/null || true
rm -f "$OPEN_FIFO"

# ---- after the window: the shader translation of every install the Prepare step seeded, on the host's GPU
sort -u "$PENDING" | while IFS= read -r dest; do
    [[ -n "$dest" && -x "$dest/totk" && -f "$dest/seed-answers.bin" ]] || continue
    bundle_container_libs "$dest" || true
    missing=$(ldd "$dest/totk" 2>/dev/null | awk '/not found/ {print $1}')
    if [[ -n "$missing" ]]; then
        say "totk needs libraries the system lacks: $(echo $missing)"
        say "Fedora: sudo dnf install SDL3 libvpx opus libzstd   Ubuntu/Debian: sudo apt install libsdl3-0 libvpx9 libopus0 libzstd1"
        continue
    fi
    shader_status=0
    if [[ ! -f "$dest/shader-prepared.bin" ]]; then
        say "preparing shaders in $dest (a few minutes, uses the GPU)..."
        (cd "$dest" && ./totk --prepare-shaders) || shader_status=$?
    elif [[ -s "$dest/shader-prepare-journal.bin" ]]; then
        shader_status=1
    fi
    retry=0
    while [[ "$shader_status" -ne 0 && -s "$dest/shader-prepare-journal.bin" && "$retry" -lt 3 ]]; do
        retry=$((retry + 1))
        say "the graphics driver crashed; retrying without the variants it was building ($retry/3)..."
        shader_status=0
        (cd "$dest" && ./totk --warm-shaders) || shader_status=$?
    done
    if [[ "$shader_status" -ne 0 ]]; then
        say "shader preparation failed; the game still runs, with stutter at first"
    fi
    if [[ -d "$dest/shader-cache" ]]; then
        say "packing the shader cache in $dest..."
        python3 "$ROOT/tools/pack_shader_cache.py" "$dest/shader-cache" || say "shader cache packing failed; the game still runs"
    fi
    say "ready: cd \"$dest\" && ./totk"
done
rm -f "$PENDING"
