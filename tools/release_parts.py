"""Write kingdom-linux.txt and kingdom-windows.txt for a GitHub release (installer/kingdom_update.py).

Each list names the release tag and one or more download parts (sha256, size, file name, https URL). Upload the lists
with the zip and AppImage when you publish the release.

    python tools/release_parts.py --tag v0.5.4 \\
        --windows build/release/TotK-Setup-0.5.4-windows.zip \\
        --linux build/release/TotK-Setup-0.5.4-x86_64.AppImage
"""
import argparse
import hashlib
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))

DEFAULT_REPO = 'aismor/kingdom-recomp'
CHUNK = 1 << 20


def sha256_file(path):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        for block in iter(lambda: f.read(CHUNK), b''):
            h.update(block)
    return h.hexdigest()


def part_lines(path, tag, repo):
    path = path.resolve()
    if not path.is_file():
        raise SystemExit(f'not a file: {path}')
    name = path.name
    url = f'https://github.com/{repo}/releases/download/{tag}/{name}'
    st = path.stat()
    yield f'part {sha256_file(path)} {st.st_size} {name} {url}'


def write_list(out, tag, files, repo):
    files = [Path(p).resolve() for p in files]
    lines = [f'tag {tag}', '']
    for path in files:
        lines.extend(part_lines(path, tag, repo))
    text = '\n'.join(lines) + '\n'
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(text, encoding='utf-8')
    print(f'{out}: {len(files)} part(s)')


def verify_list(path):
    from installer import kingdom_update
    text = path.read_text(encoding='utf-8')
    tag, parts = kingdom_update.parse_list(text)
    print(f'{path}: tag {tag!r}, {len(parts)} part(s)')


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument('--tag', required=True, help='Git tag, e.g. v0.5.4')
    ap.add_argument('--repo', default=DEFAULT_REPO, help=f'GitHub repo (default {DEFAULT_REPO})')
    ap.add_argument('--out', type=Path, default=Path('build/release'),
                    help='folder for kingdom-windows.txt and kingdom-linux.txt')
    ap.add_argument('--windows', type=Path, action='append', default=[], metavar='FILE',
                    help='Windows setup zip (repeat for multiple parts)')
    ap.add_argument('--linux', type=Path, action='append', default=[], metavar='FILE',
                    help='Linux AppImage (repeat for multiple parts)')
    ap.add_argument('--verify', action='store_true', help='parse existing lists in --out and exit')
    args = ap.parse_args()
    if args.verify:
        for name in ('kingdom-windows.txt', 'kingdom-linux.txt'):
            path = args.out / name
            if path.is_file():
                verify_list(path)
        return
    if not args.windows and not args.linux:
        ap.error('pass --windows and/or --linux, or use --verify')
    if args.windows:
        write_list(args.out / 'kingdom-windows.txt', args.tag, args.windows, args.repo)
    if args.linux:
        write_list(args.out / 'kingdom-linux.txt', args.tag, args.linux, args.repo)


if __name__ == '__main__':
    main()