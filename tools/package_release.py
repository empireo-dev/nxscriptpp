#!/usr/bin/env python3
"""Package an nxscriptpp Release build, documentation, and license notices."""

import argparse
from pathlib import Path
import re
import shutil
import subprocess
import tarfile
import tempfile
from zipfile import ZIP_DEFLATED, ZipFile


ROOT = Path(__file__).resolve().parents[1]


def include_docs(target):
    for name in ('BUILDING.md', 'README.md', 'USAGE.md'):
        shutil.copy2(ROOT / name, target)

    destination = target / 'docs'
    destination.mkdir()
    for document in sorted((ROOT / 'docs').iterdir()):
        if document.is_file():
            shutil.copy2(document, destination)


def include_licenses(target, build):
    destination = target / 'licenses'
    destination.mkdir(parents=True)
    shutil.copyfile(ROOT / 'LICENSE', target / 'LICENSE')
    vendor = ROOT / 'lib'
    for library in ('ftxui', 'pycdc', 'python273', 'rotor', 'zlib'):
        shutil.copyfile(vendor / library / 'LICENSE', destination / f'{library}.txt')
    shutil.copyfile(build / '_deps/boost-src/LICENSE_1_0.txt', destination / 'Boost.txt')
    npk = build / '_deps/npkextpp_source-src'
    shutil.copyfile(npk / 'LICENSE', destination / 'npkextpp.txt')
    for codec in ('lz4', 'zstd', 'libdeflate'):
        shutil.copyfile(npk / 'lib' / codec / 'LICENSE', destination / f'{codec}.txt')
    header = (vendor / 'cli11/CLI11.hpp').read_text(encoding='utf-8')
    notice = header.split('#pragma once', 1)[0]
    (destination / 'CLI11.txt').write_text(notice, encoding='utf-8')
    modules = vendor / 'python_modules'
    for name in ('COPYING-GPL-3.0', 'LICENSE-literal27.txt'):
        shutil.copyfile(modules / name, destination / name)
    with tarfile.open(modules / 'python_modules.tar.gz') as archive:
        for name, member in {
            'xdis.txt': 'xdis-3.9.1.dist-info/COPYING',
            'spark_parser.txt': 'spark_parser-1.8.9.dist-info/LICENSE',
            'click.txt': 'click-7.1.2.dist-info/LICENSE.rst',
        }.items():
            with archive.extractfile(member) as license_file:
                (destination / name).write_bytes(license_file.read())


def package_source(version, build, output):
    boost = next((build / '_deps').rglob('boost-*-cmake.tar.xz'))
    boost_dir = boost.name.removesuffix('-cmake.tar.xz')
    name = f'nxscriptpp-{version}-source'
    package = output / f'{name}.zip'
    subprocess.run(['git', 'archive', '--format=zip', f'--prefix={name}/',
                    '-o', str(package), 'HEAD'], cwd=ROOT, check=True)
    guide = f'''# Build nxscriptpp {version}

Use CMake 3.25 or newer, Ninja, and a C++23 compiler. On Windows, use an x64
Visual Studio Developer PowerShell.

From the extracted source directory, unpack the bundled Boost archive.

```text
cmake -E make_directory out
cmake -E chdir out cmake -E tar xf ../lib/{boost.name}
```

On Linux, build with Bash and find the executable at `out/bin/nxscriptpp`.

```sh
cmake --preset build "-DFETCHCONTENT_SOURCE_DIR_BOOST=$PWD/out/{boost_dir}"
cmake --build --preset build --parallel
```

On Windows, build with PowerShell and find the executable at
`out/bin-win/nxscriptpp.exe`.

```powershell
cmake --preset build-win "-DFETCHCONTENT_SOURCE_DIR_BOOST=$PWD/out/{boost_dir}"
cmake --build --preset build-win --parallel
```
'''
    with ZipFile(package, 'a', compression=ZIP_DEFLATED) as archive:
        archive.write(boost, f'{name}/lib/{boost.name}')
        archive.writestr(f'{name}/BUILD.md', guide)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('tag')
    parser.add_argument('platform', choices=['linux', 'windows'])
    args = parser.parse_args()
    if not re.fullmatch(r'v[0-9]+(?:\.[0-9]+){1,2}(?:-[0-9A-Za-z][0-9A-Za-z.-]*)?', args.tag):
        parser.error('expected a version tag such as v0.9 or v1.2.3')

    version = args.tag[1:]
    windows = args.platform == 'windows'
    build = ROOT / 'out' / ('build-win' if windows else 'build')
    output = build / 'release-assets'
    output.mkdir(exist_ok=True)
    executable = ROOT / 'out' / ('bin-win/nxscriptpp.exe' if windows else 'bin/nxscriptpp')
    subprocess.run([str(executable), '--help'], check=True)
    platform = 'win' if windows else 'linux'
    name = f'nxscriptpp-{platform}-{version}'
    with tempfile.TemporaryDirectory(dir=build) as staging:
        package = Path(staging) / name
        include_licenses(package, build)
        include_docs(package)
        shutil.copy2(executable, package)
        shutil.make_archive(str(output / name), 'zip' if windows else 'gztar', staging, name)
    if not windows:
        package_source(version, build, output)


if __name__ == '__main__':
    main()
