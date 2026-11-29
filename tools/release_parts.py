"""The update lists of a release: kingdom-windows.txt and kingdom-linux.txt (installer/kingdom_update.py reads them).

    python tools/release_parts.py --tag v0.3.3-aismor dist/

Each list names the tag and one part per release file of its platform (the Windows zip, the Linux AppImage) with its
SHA-256, size and download link on the tag's GitHub release. .github/workflows/release.yml runs it on the downloaded
artifacts before publishing, so the lists ship with the files they describe.
"""
import argparse
import hashlib
import re
import sys
from pathlib import Path

REPO = 'aismor/kingdom-recomp'
PLATFORMS = {'windows': ('kingdom-windows.txt', re.compile(r'^Kingdom-Setup-.+-windows\.zip$')),
             'linux': ('kingdom-linux.txt', re.compile(r'^Kingdom-Setup-.+-x86_64\.AppImage$'))}


def sha256_file(path):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        for block in iter(lambda: f.read(1 << 20), b''):
            h.update(block)
    return h.hexdigest()


def write_lists(folder, tag, repo=REPO):
    """Writes the list of every platform that has a file in folder; returns the lists written."""
    written = []
    for name, pattern in PLATFORMS.values():
        files = sorted(p for p in folder.iterdir() if p.is_file() and pattern.match(p.name))
        if not files:
            continue
        lines = [f'tag {tag}']
        for p in files:
            url = f'https://github.com/{repo}/releases/download/{tag}/{p.name}'
            lines.append(f'part {sha256_file(p)} {p.stat().st_size} {p.name} {url}')
        out = folder / name
        out.write_text('\n'.join(lines) + '\n', encoding='utf-8', newline='\n')
        written.append(out)
    return written


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument('folder', type=Path, help='the folder holding the release files')
    ap.add_argument('--tag', required=True, help='the release tag, v<VERSION>')
    ap.add_argument('--repo', default=REPO)
    args = ap.parse_args(argv)
    if not re.fullmatch(r'v\d+\.\d+\.\d+[0-9A-Za-z._+-]*', args.tag):
        sys.exit(f'{args.tag}: not a release tag (v<VERSION>)')
    written = write_lists(args.folder, args.tag, args.repo)
    if not written:
        sys.exit(f'{args.folder}: no release file to list')
    for p in written:
        print(p)
    return 0


if __name__ == '__main__':
    sys.exit(main())
