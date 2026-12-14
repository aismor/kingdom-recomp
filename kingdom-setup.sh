#!/usr/bin/env bash
# Kingdom Recomp installer for Linux: opens the installer window (installer/webview_app.py, else installer/gui.py) in a podman container that holds
# the whole toolchain (tools/linux/Containerfile), so the host needs only podman, a Vulkan driver and the libraries
# totk links (SDL3, libvpx, opus, zstd).
#
# The host check (installer/hostcheck.c) and the shader translation (totk --prepare-shaders) need the GPU, which the
# container does not see: this script runs both on the host, before and after the window.
#
# Usage: ./kingdom-setup.sh            (from the repository checkout)
set -euo pipefail

ROOT=$(cd "$(dirname "$(readlink -f "${BASH_SOURCE[0]}")")" && pwd -P)
SETUP="$ROOT/build/setup"
MNG_URL=https://github.com/ly05010419/MacNativeGames.git
MNG_COMMIT=b75be8cfa704df3701e86130c8ced268e79d6b11   # tools/make_release.py MNG_COMMIT

say() { printf '\033[1m[kingdom-setup]\033[0m %s\n' "$*"; }
die() { printf '\033[1;31m[kingdom-setup]\033[0m %s\n' "$*" >&2; exit 1; }

command -v podman >/dev/null || die "podman not found. Fedora: sudo dnf install podman; Ubuntu/Debian: sudo apt install podman"
mkdir -p "$SETUP"

# ---- container image: rebuilt when its recipe or the installer's Python packages change
TAG=$(cat "$ROOT/tools/linux/Containerfile" "$ROOT/tools/requirements-installer.txt" | sha256sum | cut -c1-12)
IMAGE="localhost/kingdom-setup:$TAG"
ARCHIVE="$SETUP/kingdom-setup.image"
META="$SETUP/.image"
if ! podman image exists "$IMAGE"; then
    if [[ -f "$ARCHIVE" ]]; then
        say "loading the setup container from $ARCHIVE ..."
        podman load -i "$ARCHIVE"
    fi
fi
if ! podman image exists "$IMAGE"; then
    say "building the container image (first run only, a few minutes)..."
    podman build -t "$IMAGE" -f "$ROOT/tools/linux/Containerfile" "$ROOT/tools"
    say "saving $ARCHIVE (reuse with: podman load -i $ARCHIVE)"
    podman save -o "$ARCHIVE" "$IMAGE"
fi
printf '%s\n' "$IMAGE" > "$META"

# Paths the window may pick (game files, install folder) are mounted at the same place, so the paths totk.exe has
# built in (exefs, romfs, profile) are the same on the host.
MOUNTS=(-v "$ROOT:$ROOT")
for dir in "$HOME" /run/media /media /mnt; do
    if [[ -d "$dir" && "$dir" != "$ROOT" ]]; then MOUNTS+=(-v "$dir:$dir"); fi
done
REAL_HOME=$(readlink -f "$HOME")
if [[ "$REAL_HOME" != "$HOME" ]]; then
    MOUNTS+=(-v "$REAL_HOME:$REAL_HOME")
fi
# Fedora Atomic and others: /home links to /var/home, so the home has two names; both must name it in the container.
ALIAS="/home/$(id -un)"
if [[ "$ALIAS" != "$HOME" && "$(readlink -f "$ALIAS" 2>/dev/null)" == "$(readlink -f "$HOME")" ]]; then
    MOUNTS+=(-v "$HOME:$ALIAS")
fi

box() {   # box [podman run options] -- command...
    local opts=()
    while [[ $# -gt 0 && "$1" != "--" ]]; do opts+=("$1"); shift; done
    shift
    podman run --rm --userns=keep-id --security-opt label=disable "${MOUNTS[@]}" -e HOME="$HOME" -w "$ROOT" \
        "${opts[@]}" "$IMAGE" "$@"
}

# The install compiles inside the setup container (its libvpx soname). The host may ship a newer libvpx with another
# soname (Fedora 45: libvpx.so.12 while the container still has libvpx.so.9). Copy the linked library beside totk.
bundle_container_libs() {
    local dest="$1"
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
        say "totk still needs: $missing"
        [[ ":$missing:" != *:libvpx.so.9:* ]] || say "run: LD_LIBRARY_PATH=\"$dest\" $dest/totk"
        return 1
    fi
    return 0
}

# ---- host check: CPU (x86-64-v2 or v3) and a Vulkan 1.3 device, probed on the host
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
for library in ('SDL3', 'opus', 'vpx', 'zstd'):
    path = ctypes.util.find_library(library)
    try:
        if not path:
            raise OSError('library not found')
        ctypes.CDLL(path)
    except OSError as e:
        sys.exit(f'[kingdom-setup] Install the host runtime library {library} before building: {e}')
print('[kingdom-setup] ' + ', '.join(f"{d['name']} (Vulkan {d['api'][0]}.{d['api'][1]})" for d in h['devices']))
EOF
HOST_CPU=$(python3 -c 'import json,sys; print("v3" if json.loads(sys.argv[1])["x86_64_v3"] else "v2")' "$HOST_JSON")

# ---- what the installer steps run, built once in the container (installer/layout.py, Linux dev layout)
if [[ ! -x "$ROOT/toolchain/hactool/hactool" ]]; then
    say "building hactool..."
    box -- python tools/build_hactool.py
fi
if [[ ! -f "$ROOT/build/xlate/totk_xlate" ]]; then
    say "building the shader translator (first run only, several minutes)..."
    box -- python tools/build_xlate.py
fi
if [[ ! -d "$ROOT/refs/MacNativeGames/.git" ]]; then
    say "fetching the shader list (MacNativeGames)..."
    box -- bash -euc '
        REPO=refs/MacNativeGames
        [[ -d "$REPO/.git" ]] || git clone -q --filter=blob:none --no-checkout "$1" "$REPO"
        git -C "$REPO" fetch -q origin "$2"
        git -C "$REPO" checkout -q FETCH_HEAD' _ "$MNG_URL" "$MNG_COMMIT"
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

PENDING="$SETUP/pending-shaders"
: > "$PENDING"
# "Open folder" in the window: the container has no file manager, so the host opens what the window writes here.
OPEN_FIFO="$SETUP/open-folder"
rm -f "$OPEN_FIFO" && mkfifo "$OPEN_FIFO"
( while read -r dir < "$OPEN_FIFO"; do xdg-open "$dir" >/dev/null 2>&1 & done ) &
OPENER=$!
trap 'kill "$OPENER" 2>/dev/null || true; rm -f "$OPEN_FIFO"' EXIT
say "opening the installer window..."
box "${DISPLAY_OPTS[@]}" -e KINGDOM_HOST_CHECKED=1 -e KINGDOM_HOST_CPU="$HOST_CPU" \
    -e KINGDOM_PENDING_SHADERS="$PENDING" -e KINGDOM_OPEN_FIFO="$OPEN_FIFO" -- python -m installer.webview_app "$@"
kill "$OPENER" 2>/dev/null || true
rm -f "$OPEN_FIFO"

# ---- after the window: the shader translation of every install the Prepare step seeded, on the host's GPU
sort -u "$PENDING" | while IFS= read -r dest; do
    [[ -n "$dest" && -x "$dest/totk" && -f "$dest/seed-answers.bin" ]] || continue
    if ! bundle_container_libs "$dest"; then
        missing=$(ldd "$dest/totk" 2>/dev/null | awk '/not found/ {print $1}')
        if [[ -n "$missing" ]]; then
            say "totk needs libraries the system lacks: $(echo $missing)"
            say "Fedora: sudo dnf install SDL3 libvpx opus libzstd   Ubuntu/Debian: sudo apt install libsdl3-0 libvpx9 libopus0 libzstd1"
            die "install the missing runtime libraries and run setup again to finish shader preparation"
        fi
    fi
    missing=$(ldd "$dest/totk" 2>/dev/null | awk '/not found/ {print $1}')
    if [[ -n "$missing" ]]; then
        say "totk needs libraries the system lacks: $(echo $missing)"
        say "Fedora: sudo dnf install SDL3 libvpx opus libzstd   Ubuntu/Debian: sudo apt install libsdl3-0 libvpx9 libopus0 libzstd1"
        die "install the missing runtime libraries and run setup again to finish shader preparation"
    fi
    if [[ ! -f "$dest/shader-prepared.bin" ]]; then
        say "preparing shaders in $dest (a few minutes, uses the GPU)..."
        (cd "$dest" && ./totk --prepare-shaders) || die "shader preparation failed; run setup again to resume"
    fi
    [[ -f "$dest/shader-prepared.bin" ]] || die "shader preparation did not finish in $dest"
    box -- python tools/pack_shader_cache.py "$dest/shader-cache"
    say "ready: cd \"$dest\" && ./totk"
done
rm -f "$PENDING"
