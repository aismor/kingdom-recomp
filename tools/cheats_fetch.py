"""Finds community cheat files for the game on GitHub and installs one into an install folder's mods.

    python tools/cheats_fetch.py search [--bid BID | --dest DIR] [--query TEXT] [--json]
    python tools/cheats_fetch.py install --dest DIR --source JSON [--bid BID] [--json]

search lists the Atmosphere cheat files for a build id (the game version: docs/cheats.md) from these sources:

    switch-cheats-db   HamletDuFromage/switch-cheats-db: cheats/, cheats_gbatemp/ and cheats_gfx/<title id>.json, one
                       object per build id holding each cheat's text by name (read from raw.githubusercontent.com, which
                       the API limit does not count)
    NX-60FPS-RES-GFX   ChanseyIsTheBest/NX-60FPS-RES-GFX-Cheats: titles/<title id>/cheats/<build id>.txt
    code search        with GITHUB_TOKEN set: every public repository with a file named <build id>.txt that mentions
                       the title id (GitHub's code search needs a token)

--query keeps the files with a cheat name or repository containing the text. --dest picks the build id of the version
installed there (totk-install.json), 1.4.3 when it names none. install downloads the result again (https only,
GitHub hosts only), writes mods/<mod>/cheats/<build id>.txt and answers where. The mod folder is named after the
source, so installing the same source again replaces it and keeps the cheats' switches (their hash includes the folder
name, docs/cheats.md).

Cheats come from third parties and are not checked here; the setup and the in-game menu ask before installing. Code
cheats need the game rebuilt: the game opens the setup's rebuild on its next start.

--json prints one JSON object (the setup window reads it); without it a readable list. Errors are
{"error": "<id or text>"}; rate_limited when GitHub refused for its hourly limit. Standard library only; the token is
sent in the Authorization header and never printed.

--tsv FILE writes the answer for the in-game menu (runtime/cheats.c cheats_find_*), which reads no JSON, atomically,
one record per line and tab-separated fields without tabs or line breaks in them:

    search  ok|error  <error>  <1 when the code search ran>       then per result:  <index>  <repo/path>  <count>  <names>
    install ok|error  <error>  <mod folder>  <count>

and search keeps its results in FILE.json, from which install --from FILE.json --pick INDEX takes the one to install.
"""
import argparse
import json
import os
import re
import sys
import urllib.error
import urllib.parse
import urllib.request
from pathlib import Path

TITLE_ID = '0100F2C0115B6000'
VERSION_BIDS = {'1.2.1': '9B4E43650501A4D4', '1.4.3': '277178B7DBA1B6D4'}
DEFAULT_VERSION = '1.4.3'
DB_REPO = 'HamletDuFromage/switch-cheats-db'
DB_FOLDERS = ('cheats', 'cheats_gbatemp', 'cheats_gfx')
GFX_REPO = 'ChanseyIsTheBest/NX-60FPS-RES-GFX-Cheats'
HOSTS = ('raw.githubusercontent.com', 'api.github.com', 'github.com')
MAX_BYTES = 16 << 20
TIMEOUT = 20
WARNING = ('Cheat files come from third parties and are not checked by Kingdom Recomp. They can crash the game or '
           'damage saves: back up your saves first.')


class FetchError(Exception):
    pass


def https(url):
    """Only https links to GitHub's hosts are fetched, redirects included."""
    parts = urllib.parse.urlsplit(url if isinstance(url, str) else '')
    if parts.scheme != 'https' or parts.hostname not in HOSTS + ('objects.githubusercontent.com',):
        raise FetchError(f'not a GitHub https link: {url!r}')
    return url


class Redirects(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, req, fp, code, msg, headers, newurl):
        return super().redirect_request(req, fp, code, msg, headers, https(newurl))


OPENER = urllib.request.build_opener(Redirects)


def get(url, api=False):
    headers = {'User-Agent': 'kingdom-recomp-cheats'}
    if api:
        headers['Accept'] = 'application/vnd.github+json'
        token = os.environ.get('GITHUB_TOKEN', '').strip()
        if token:
            headers['Authorization'] = f'Bearer {token}'
    try:
        with OPENER.open(urllib.request.Request(https(url), headers=headers), timeout=TIMEOUT) as r:
            data = r.read(MAX_BYTES + 1)
    except urllib.error.HTTPError as e:
        if e.code in (403, 429) and e.headers.get('X-RateLimit-Remaining') == '0':
            raise FetchError('rate_limited')
        if e.code == 404:
            return None
        raise FetchError(f'GitHub answered {e.code}')
    except (OSError, urllib.error.URLError) as e:
        raise FetchError(str(getattr(e, 'reason', e)) or type(e).__name__)
    if len(data) > MAX_BYTES:
        raise FetchError('the file is larger than expected')
    return data


def raw(repo, branch, path):
    return f'https://raw.githubusercontent.com/{repo}/{branch}/{urllib.parse.quote(path)}'


def cheat_names(text):
    """The [name] and {name} lines of a cheat file, without the title line (the one naming TID=)."""
    names = []
    for line in text.splitlines():
        m = re.match(r'^\s*[\[{](.+)[\]}]\s*$', line)
        if m and 'TID=' not in m.group(1).upper():
            names.append(m.group(1).strip())
    return names


def bid_of(dest):
    """The build id of the game version installed in dest (totk-install.json), the 1.4.3 one when it names none."""
    version = DEFAULT_VERSION
    try:
        state = json.loads((Path(dest) / 'totk-install.json').read_text(encoding='utf-8'))
        version = state.get('version') or version
    except (OSError, ValueError, AttributeError):
        pass
    return VERSION_BIDS.get(version, VERSION_BIDS[DEFAULT_VERSION])


# ---- sources ------------------------------------------------------------------------------------------------------

def from_db(bid):
    """switch-cheats-db: one result per folder whose title file has this build id."""
    out = []
    for folder in DB_FOLDERS:
        path = f'{folder}/{TITLE_ID}.json'
        data = get(raw(DB_REPO, 'master', path))
        if not data:
            continue
        try:
            entries = json.loads(data.decode('utf-8')).get(bid)
        except (ValueError, AttributeError):
            continue
        if not isinstance(entries, dict) or not entries:
            continue
        names = [n.strip('[]{} ') for n in entries if isinstance(entries[n], str)]
        out.append({'id': f'db:{folder}', 'repo': DB_REPO, 'path': path, 'kind': 'db', 'bid': bid,
                    'url': raw(DB_REPO, 'master', path), 'names': names,
                    'mod': f'Community {folder.replace("_", " ")}'})
    return out


def from_gfx(bid):
    path = f'titles/{TITLE_ID}/cheats/{bid}.txt'
    url = raw(GFX_REPO, 'main', path)
    data = get(url)
    if not data:
        return []
    return [{'id': 'gfx', 'repo': GFX_REPO, 'path': path, 'kind': 'txt', 'bid': bid, 'url': url,
             'names': cheat_names(data.decode('utf-8', errors='replace')), 'mod': 'Community 60FPS-RES-GFX'}]


def from_code_search(bid):
    """GitHub code search, which needs a token: files named <bid>.txt mentioning the title id."""
    if not os.environ.get('GITHUB_TOKEN', '').strip():
        return []
    q = urllib.parse.quote(f'filename:{bid}.txt {TITLE_ID}')
    data = get(f'https://api.github.com/search/code?q={q}&per_page=30', api=True)
    items = json.loads(data.decode('utf-8')).get('items', []) if data else []
    out = []
    for item in items:
        repo = (item.get('repository') or {}).get('full_name', '')
        path = item.get('path', '')
        if not repo or repo in (DB_REPO, GFX_REPO) or not path.upper().endswith(f'{bid}.TXT'):
            continue
        branch = (item.get('repository') or {}).get('default_branch') or 'HEAD'
        out.append({'id': f'code:{repo}:{path}', 'repo': repo, 'path': path, 'kind': 'txt', 'bid': bid,
                    'url': raw(repo, branch, path), 'names': [],
                    'mod': 'Community ' + re.sub(r'[^0-9A-Za-z._ -]', '-', repo.replace('/', ' '))[:60]})
    return out


def search(bid, query=''):
    results, errors = [], []
    for source in (from_db, from_gfx, from_code_search):
        try:
            results += source(bid)
        except FetchError as e:
            errors.append(str(e))
    q = query.strip().lower()
    if q:
        results = [r for r in results if q in r['repo'].lower() or any(q in n.lower() for n in r['names'])]
    out = {'bid': bid, 'results': results, 'warning': WARNING,
           'searched_all': bool(os.environ.get('GITHUB_TOKEN', '').strip())}
    if not results and errors:
        out['error'] = 'rate_limited' if 'rate_limited' in errors else errors[0]
    return out


# ---- install ------------------------------------------------------------------------------------------------------

def cheat_text(source):
    """The cheat file of a search result, downloaded again from its link."""
    data = get(source['url'])
    if not data:
        raise FetchError('the file is gone from GitHub')
    if source.get('kind') == 'db':
        entries = json.loads(data.decode('utf-8')).get(source['bid'])
        if not isinstance(entries, dict):
            raise FetchError('the build id is gone from the file')
        body = ''.join(text if text.endswith('\n') else text + '\n' for text in entries.values()
                       if isinstance(text, str))
    else:
        body = data.decode('utf-8', errors='replace')
    title = f'[The Legend of Zelda: Tears of the Kingdom TID={TITLE_ID} BID={source["bid"]}]\n'
    attribution = f'# {source["repo"]} {source["path"]}\n'
    return attribution + title + '\n' + body.replace('\r\n', '\n')


def install(dest, source):
    dest = Path(dest)
    if not dest.is_dir():
        raise FetchError(f'{dest}: no such folder')
    bid = source.get('bid', '')
    if not re.fullmatch(r'[0-9A-F]{16}', bid):
        raise FetchError('bad build id')
    mod = re.sub(r'[^0-9A-Za-z._ -]', '-', str(source.get('mod') or 'Community cheats')).strip(' .')[:80]
    if not mod:
        raise FetchError('bad mod name')
    text = cheat_text(source)
    names = cheat_names(text)
    if not names:
        raise FetchError('the file holds no cheat')
    folder = dest / 'mods' / mod / 'cheats'
    folder.mkdir(parents=True, exist_ok=True)
    path = folder / f'{bid}.txt'
    tmp = path.with_name(path.name + '.tmp')
    tmp.write_text(text, encoding='utf-8', newline='\n')
    os.replace(tmp, path)
    return {'ok': True, 'path': str(path), 'mod': mod, 'count': len(names)}


def write_atomic(path, text):
    path.parent.mkdir(parents=True, exist_ok=True)
    tmp = path.with_name(path.name + '.tmp')
    tmp.write_text(text, encoding='utf-8', newline='\n')
    os.replace(tmp, path)


def write_tsv(path, cmd, obj):
    def field(v):
        return re.sub(r'[\t\r\n]+', ' ', str(v))[:400]
    error = obj.get('error', '')
    rows = [[cmd, 'error' if error else 'ok', error]]
    if cmd == 'search':
        rows[0].append('1' if obj.get('searched_all') else '0')
        for k, r in enumerate(obj.get('results', [])):
            rows.append([k, f"{r['repo']}/{r['path']}", len(r['names']), '; '.join(r['names'])])
        # the results first: the menu reads FILE once it is there
        write_atomic(path.with_name(path.name + '.json'), json.dumps(obj, ensure_ascii=False))
    else:
        rows[0] += [obj.get('mod', ''), obj.get('count', 0)]
    write_atomic(path, ''.join('\t'.join(field(v) for v in row) + '\n' for row in rows))


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    sub = ap.add_subparsers(dest='cmd', required=True)
    s = sub.add_parser('search')
    s.add_argument('--bid')
    s.add_argument('--dest', type=Path)
    s.add_argument('--query', default='')
    s.add_argument('--json', action='store_true')
    s.add_argument('--tsv', type=Path)
    i = sub.add_parser('install')
    i.add_argument('--dest', type=Path, required=True)
    src = i.add_mutually_exclusive_group(required=True)
    src.add_argument('--source', help='one search result, as JSON')
    src.add_argument('--from', dest='from_file', type=Path, help='the FILE.json a search --tsv FILE wrote')
    i.add_argument('--pick', type=int, default=0, help='with --from: the index of the result')
    i.add_argument('--bid')
    i.add_argument('--json', action='store_true')
    i.add_argument('--tsv', type=Path)
    args = ap.parse_args(argv)

    def answer(obj):
        if args.tsv:
            write_tsv(args.tsv, args.cmd, obj)
        if args.json:
            sys.stdout.write(json.dumps(obj, ensure_ascii=False) + '\n')
        elif 'error' in obj:
            print('error:', obj['error'])
        elif args.cmd == 'search':
            print(WARNING)
            for r in obj['results']:
                print(f"{r['repo']}  {r['path']}  ({len(r['names'])} cheats)")
        else:
            print(f"{obj['path']}: {obj['count']} cheats")
        return 0 if 'error' not in obj else 1

    try:
        if args.cmd == 'search':
            bid = (args.bid or (bid_of(args.dest) if args.dest else VERSION_BIDS[DEFAULT_VERSION])).upper()
            return answer(search(bid, args.query))
        try:
            if args.from_file:
                results = json.loads(args.from_file.read_text(encoding='utf-8')).get('results', [])
                source = results[args.pick] if 0 <= args.pick < len(results) else None
            else:
                source = json.loads(args.source)
        except (OSError, ValueError, AttributeError):
            return answer({'ok': False, 'error': 'bad source'})
        if not isinstance(source, dict) or not isinstance(source.get('url'), str):
            return answer({'ok': False, 'error': 'bad source'})
        if args.bid:
            source['bid'] = args.bid.upper()
        return answer(install(args.dest, source))
    except FetchError as e:
        return answer({'ok': False, 'error': str(e)})


if __name__ == '__main__':
    sys.exit(main())
