#!/usr/bin/env python3
"""Bundle a committed pycdcplus revision locally and update the CMake pin."""
import argparse
import gzip
import hashlib
import json
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[1]
DESTINATION = ROOT / 'third_party/pycdc'


def bundle(source, revision):
    commit = subprocess.check_output(
        ['git', 'rev-parse', '--verify', '--end-of-options', revision + '^{commit}'],
        cwd=source, text=True).strip()
    archive = 'pycdcplus-' + commit + '.tar.gz'
    content = subprocess.check_output(
        ['git', 'archive', '--format=tar', '--prefix=pycdcplus-' + commit + '/', commit], cwd=source)
    content = gzip.compress(content, mtime=0)
    manifest_path = DESTINATION / 'SOURCE.json'
    previous = json.loads(manifest_path.read_text()) if manifest_path.exists() else {}
    (DESTINATION / archive).write_bytes(content)
    manifest = dict(repository='https://github.com/empireo-dev/pycdcplus', revision=commit,
                    upstream_base='b4289760970dbc399684f1e155ec6d1ea1cc787e',
                    archive=archive, sha256=hashlib.sha256(content).hexdigest())
    manifest_path.write_text(json.dumps(manifest, indent=2) + '\n')
    old_name = previous.get('archive', '')
    if old_name != archive and old_name.startswith('pycdcplus-') and Path(old_name).name == old_name:
        (DESTINATION / old_name).unlink(missing_ok=True)
    print(json.dumps(manifest, indent=2))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, default=ROOT.parent / 'pycdcplus')
    parser.add_argument('--revision', default='HEAD', help='committed revision; working-tree changes are excluded')
    args = parser.parse_args()
    bundle(args.source.resolve(), args.revision)
