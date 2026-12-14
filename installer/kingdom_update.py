"""Setup updates from the project's GitHub releases (aismor/kingdom-recomp).

The setup asks GitHub for the latest release when its window opens. A release carries one list per platform,
kingdom-linux.txt and kingdom-windows.txt (tools/release_parts.py writes them from the release files):

    tag <tag>
    part <sha256> <bytes> <file name> <https url>

The update downloads every part into the cache (XDG_CACHE_HOME/kingdom-setup or %LOCALAPPDATA%\\kingdom-setup), keeps
a part that is already there with the same SHA-256, checks size and SHA-256 of each download, and only then replaces
anything: the AppImage file beside the running one on Linux, a new release folder beside this one on Windows. The new
setup starts and this one closes. A repository checkout (kingdom-setup.sh) is never replaced: its window only links to
the release page.

KINGDOM_NO_UPDATE_CHECK=1 skips the check (offline machines, tests). Nothing here raises to the window except
UpdateError, whose id is a catalog text.
"""
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import urllib.error
import urllib.request
import zipfile
from dataclasses import dataclass, field
from pathlib import Path

REPO = 'aismor/kingdom-recomp'
LATEST_API = f'https://api.github.com/repos/{REPO}/releases/latest'
NO_CHECK_ENV = 'KINGDOM_NO_UPDATE_CHECK'
LISTS = {'linux': 'kingdom-linux.txt', 'windows': 'kingdom-windows.txt'}
MAX_PART = 4 << 30       # no release file is this big: a download that is stops there
MAX_LIST = 1 << 20
CHUNK = 1 << 20


class UpdateError(Exception):
    def __init__(self, id, **params):
        super().__init__(id)
        self.id, self.params = id, params


@dataclass
class Release:
    tag: str
    page: str
    notes: str = ''
    assets: dict = field(default_factory=dict)   # file name -> download url


@dataclass
class Part:
    sha: str
    size: int
    name: str
    url: str


def platform_key():
    return 'windows' if os.name == 'nt' else 'linux'


def version_key(text):
    """A release version to compare: v0.3.3-aismor, 0.3.2-aismor, 0.3.2-aismor-dev+abc1234 -> (0, 3, 3). None when the
    text names no version. A dev build counts as the release it is based on, so it is offered only newer ones."""
    m = re.match(r'^v?(\d+)\.(\d+)\.(\d+)', (text or '').strip())
    return tuple(int(n) for n in m.groups()) if m else None


def newer(current, tag):
    have, out = version_key(current), version_key(tag)
    return bool(have and out and out > have)


# ---- network ------------------------------------------------------------------------------------------------------

def https(url):
    if not isinstance(url, str) or not url.startswith('https://'):
        raise UpdateError('web.update_failed', error='not an https link')
    return url


class HttpsOnlyRedirects(urllib.request.HTTPRedirectHandler):
    """urllib follows a redirect to http: or ftp: too; a release download goes to https only."""

    def redirect_request(self, req, fp, code, msg, headers, newurl):
        return super().redirect_request(req, fp, code, msg, headers, https(newurl))


OPENER = urllib.request.build_opener(HttpsOnlyRedirects)


def request(url, accept='application/vnd.github+json'):
    return urllib.request.Request(https(url), headers={'User-Agent': 'kingdom-setup', 'Accept': accept})


def read_limited(response, limit):
    data = response.read(limit + 1)
    if len(data) > limit:
        raise UpdateError('web.update_failed', error='the answer is larger than expected')
    return data


def latest_release(timeout=6, opener=None):
    """The latest release on GitHub, or None when the check is off or GitHub does not answer."""
    if os.environ.get(NO_CHECK_ENV) == '1':
        return None
    try:
        with (opener or OPENER).open(request(LATEST_API), timeout=timeout) as r:
            body = json.loads(read_limited(r, MAX_LIST).decode('utf-8'))
    except (OSError, ValueError, UpdateError, urllib.error.URLError):
        return None
    tag = body.get('tag_name')
    if not isinstance(tag, str) or not version_key(tag):
        return None
    assets = {a.get('name'): a.get('browser_download_url') for a in body.get('assets') or []
              if isinstance(a, dict) and isinstance(a.get('browser_download_url'), str)}
    page = body.get('html_url') if str(body.get('html_url', '')).startswith('https://') else \
        f'https://github.com/{REPO}/releases/latest'
    return Release(tag=tag, page=page, notes=str(body.get('body') or ''), assets=assets)


# ---- what the window offers ---------------------------------------------------------------------------------------

def choose_mode(current, release, state, installed):
    """The launch screen's main action besides Play.

        update-setup   GitHub has a newer setup than this one
        build          the folder has no game yet
        update-game    the game was built by another setup version: running the setup on it again applies the fixes
        up-to-date     nothing to do but play"""
    if release and newer(current, release.tag):
        return 'update-setup'
    if not installed or state is None:
        return 'build'
    if state.get('release') != current:
        return 'update-game'
    return 'up-to-date'


def can_apply(layout):
    """Whether this setup can replace itself: a Windows release folder, or the Linux AppImage. A repository checkout
    updates with git."""
    if layout.dev:
        return False
    if os.name == 'nt':
        return True
    appimage = os.environ.get('APPIMAGE', '')
    return bool(appimage) and Path(appimage).is_file()


# ---- the update ---------------------------------------------------------------------------------------------------

def parse_list(text):
    """The tag and parts of a kingdom-<platform>.txt; UpdateError when a line is not one of the two forms."""
    tag, parts = '', []
    for raw in text.splitlines():
        line = raw.strip()
        if not line or line.startswith('#'):
            continue
        bits = line.split(' ')
        if bits[0] == 'tag' and len(bits) == 2:
            tag = bits[1]
        elif bits[0] == 'part' and len(bits) == 5:
            sha, size, name, url = bits[1], bits[2], bits[3], bits[4]
            # a part's name becomes a file in the cache and beside the setup: a plain name, no folders
            if (not re.fullmatch(r'[0-9a-f]{64}', sha) or not size.isdigit() or not url.startswith('https://')
                    or not re.fullmatch(r'[0-9A-Za-z._+-]{1,160}', name) or name in ('.', '..')):
                raise UpdateError('web.update_failed', error='bad part line')
            parts.append(Part(sha, int(size), name, url))
        else:
            raise UpdateError('web.update_failed', error='unknown list line')
    if not version_key(tag) or not parts:
        raise UpdateError('web.update_failed', error='the list names no release')
    return tag, parts


def cache_dir():
    if os.name == 'nt':
        base = os.environ.get('LOCALAPPDATA') or tempfile.gettempdir()
    else:
        base = os.environ.get('XDG_CACHE_HOME') or os.path.expanduser('~/.cache')
    return Path(base) / 'kingdom-setup'


def sha256_file(path):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        for block in iter(lambda: f.read(CHUNK), b''):
            h.update(block)
    return h.hexdigest()


def fetch_list(release, opener=None):
    name = LISTS[platform_key()]
    url = release.assets.get(name)
    if not url:
        raise UpdateError('web.update_no_list', name=name)
    try:
        with (opener or OPENER).open(request(url, 'application/octet-stream'), timeout=30) as r:
            return parse_list(read_limited(r, MAX_LIST).decode('utf-8'))
    except (OSError, urllib.error.URLError) as e:
        raise UpdateError('web.update_failed', error=str(e) or type(e).__name__)


def download(parts, cache, progress=None, opener=None):
    """Every part in cache/, the ones already there with their SHA-256 kept. Returns the paths in list order."""
    cache.mkdir(parents=True, exist_ok=True)
    total = sum(p.size for p in parts)
    done = 0
    paths = []
    for part in parts:
        path = cache / part.name
        if path.is_file() and path.stat().st_size == part.size and sha256_file(path) == part.sha:
            done += part.size
            paths.append(path)
            if progress:
                progress(done, total)
            continue
        tmp = path.with_name(path.name + '.part')
        h = hashlib.sha256()
        got = 0
        try:
            with (opener or OPENER).open(request(part.url, 'application/octet-stream'), timeout=60) as r, \
                    open(tmp, 'wb') as out:
                while True:
                    block = r.read(CHUNK)
                    if not block:
                        break
                    got += len(block)
                    if got > min(part.size, MAX_PART):
                        raise UpdateError('web.update_failed', error=f'{part.name} is larger than its list says')
                    h.update(block)
                    out.write(block)
                    if progress:
                        progress(done + got, total)
        except (OSError, urllib.error.URLError) as e:
            tmp.unlink(missing_ok=True)
            raise UpdateError('web.update_failed', error=str(e) or type(e).__name__)
        if got != part.size or h.hexdigest() != part.sha:
            tmp.unlink(missing_ok=True)
            raise UpdateError('web.update_bad_sha', name=part.name)
        os.replace(tmp, path)
        done += part.size
        paths.append(path)
    return paths


def install_appimage(new, running):
    """The downloaded AppImage beside the running one. The running file is removed once the new one is in place when
    the two names differ (Kingdom-Setup-<version>-x86_64.AppImage): the AppImage runtime keeps its mount open, so the
    setup running now is unaffected."""
    target = running.with_name(new.name)
    tmp = target.with_name(target.name + '.new')
    shutil.copyfile(new, tmp)
    os.chmod(tmp, 0o755)
    os.replace(tmp, target)
    if target.resolve() != running.resolve() and running.name.startswith('Kingdom-Setup-'):
        running.unlink(missing_ok=True)
    return target


def install_zip(new, root, tag):
    """The downloaded release zip unpacked beside this release folder as Kingdom-Setup-<tag>; returns its setup exe.
    The zip holds one top folder (tools/make_release.py write_zip); its members stay inside the new folder."""
    dest = root.parent / f'Kingdom-Setup-{tag.lstrip("v")}'
    staging = dest.with_name(dest.name + '.part')
    shutil.rmtree(staging, ignore_errors=True)
    staging.mkdir(parents=True)
    try:
        with zipfile.ZipFile(new) as z:
            for info in z.infolist():
                name = info.filename.replace('\\', '/')
                parts = name.split('/')
                if name.startswith('/') or '..' in parts or ':' in parts[0]:
                    raise UpdateError('web.update_failed', error='the zip has a path outside its folder')
                if len(parts) < 2 or not parts[-1]:
                    continue
                out = staging.joinpath(*parts[1:])
                out.parent.mkdir(parents=True, exist_ok=True)
                with z.open(info) as src, open(out, 'wb') as dst:
                    shutil.copyfileobj(src, dst, CHUNK)
    except (OSError, zipfile.BadZipFile) as e:
        shutil.rmtree(staging, ignore_errors=True)
        raise UpdateError('web.update_failed', error=str(e) or type(e).__name__)
    shutil.rmtree(dest, ignore_errors=True)
    os.replace(staging, dest)
    return dest / 'TotK-Setup.exe'


def apply(layout, release, progress=None, args=(), opener=None):
    """Downloads and installs the release, then starts the new setup with args. Returns True once it started."""
    if not can_apply(layout):
        raise UpdateError('web.update_manual_only')
    tag, parts = fetch_list(release, opener)
    paths = download(parts, cache_dir() / tag, progress, opener)
    if os.name == 'nt':
        new = next((p for p in paths if p.suffix == '.zip'), None)
        if new is None:
            raise UpdateError('web.update_no_list', name='*.zip')
        exe = install_zip(new, layout.root, tag)
        subprocess.Popen([str(exe), *args], cwd=str(exe.parent), close_fds=True,
                         creationflags=subprocess.DETACHED_PROCESS)
        return True
    new = next((p for p in paths if p.name.endswith('.AppImage')), None)
    if new is None:
        raise UpdateError('web.update_no_list', name='*.AppImage')
    target = install_appimage(new, Path(os.environ['APPIMAGE']))
    env = {k: v for k, v in os.environ.items() if k not in ('APPIMAGE', 'APPDIR', 'ARGV0', 'OWD')}
    subprocess.Popen([str(target), *args], env=env, close_fds=True, start_new_session=True)
    return True


if __name__ == '__main__':
    found = latest_release()
    print(json.dumps({'latest': found.tag if found else None, 'assets': sorted(found.assets) if found else []}))
    sys.exit(0)
