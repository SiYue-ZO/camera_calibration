#!/usr/bin/env python3
"""Package an installed camera-enabled build without redistributing the MVS SDK."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import re
import shlex
import shutil
import subprocess
import tempfile


def command(*args):
    return subprocess.check_output([str(arg) for arg in args], text=True).strip()


def runtime_packages(binary):
    packages = {'libc6', 'libstdc++6', 'python3'}
    dependencies = command('ldd', binary)
    if 'not found' in dependencies:
        raise RuntimeError(f'Unresolved build-machine dependencies:\n{dependencies}')
    for line in dependencies.splitlines():
        parts = line.split()
        if not parts or not parts[0].startswith('libopencv_'):
            continue
        library = Path(parts[2]).resolve()
        owner = command('dpkg-query', '--search', library).splitlines()[0].split(': ', 1)[0]
        packages.add(owner.split(':', 1)[0])
    if not any(name.startswith('libopencv-core') for name in packages):
        raise RuntimeError('Could not identify Ubuntu OpenCV runtime packages')
    return sorted(packages)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build-dir', type=Path, required=True)
    parser.add_argument('--version', required=True)
    parser.add_argument('--output-dir', type=Path, default=Path('dist'))
    args = parser.parse_args()
    if not re.fullmatch(r'[A-Za-z0-9][A-Za-z0-9._-]*', args.version):
        parser.error('Invalid package version')
    build = args.build_dir.resolve()
    cache = (build / 'CMakeCache.txt').read_text()
    if not re.search(r'^HIK_ENABLE_CAMERA:BOOL=ON$', cache, re.MULTILINE):
        parser.error('Release packages require a camera-enabled build')
    source = Path(__file__).resolve().parents[1]
    os_info = platform.freedesktop_os_release()
    if os_info['ID'] != 'ubuntu':
        parser.error('Binary packaging currently supports Ubuntu only')
    arch = platform.machine()
    name = f"camera-calibration-{args.version}-ubuntu-{os_info['VERSION_ID']}-{arch}"
    output = args.output_dir.resolve()
    output.mkdir(parents=True, exist_ok=True)
    archive = output / f'{name}.tar.gz'
    checksum = output / f'{name}.tar.gz.sha256'
    if archive.exists() or checksum.exists():
        parser.error('Package already exists; choose another version or output directory')
    with tempfile.TemporaryDirectory(prefix='hik-release-') as temporary:
        root = Path(temporary) / name
        subprocess.run(['cmake', '--install', str(build), '--prefix', str(root), '--strip'], check=True)
        binary = root / 'bin/hik_calibration'
        packages = runtime_packages(build / 'hik_calibration')
        (root / 'runtime-packages.txt').write_text('\n'.join(packages) + '\n')
        (root / 'platform.env').write_text(
            f"BUILD_OS_ID={shlex.quote(os_info['ID'])}\n"
            f"BUILD_OS_VERSION_ID={shlex.quote(os_info['VERSION_ID'])}\n"
            f'BUILD_ARCH={shlex.quote(arch)}\n')
        manifest = {
            'version': args.version,
            'git_commit': command('git', '-C', source, 'rev-parse', 'HEAD'),
            'os': os_info['ID'], 'os_version': os_info['VERSION_ID'], 'architecture': arch,
            'opencv_version': command('pkg-config', '--modversion', 'opencv4'),
            'camera_enabled': True, 'mvs_sdk_bundled': False,
            'runtime_packages': packages,
            'binary_sha256': hashlib.sha256(binary.read_bytes()).hexdigest(),
        }
        # Keep CI provenance when supplied, without embedding machine-specific SDK paths.
        if os.environ.get('HIK_SDK_REFERENCE_COMMIT'):
            manifest['sdk_reference_commit'] = os.environ['HIK_SDK_REFERENCE_COMMIT']
        (root / 'build-info.json').write_text(json.dumps(manifest, indent=2) + '\n')
        (root / 'DOWNLOAD-README.txt').write_text(
            f'{name}\n\n'
            '1. Install system runtime libraries: ./install-dependencies.sh\n'
            '2. Install the full official Hikrobot MVS SDK (not bundled).\n'
            '3. From this directory run: ./hik_calibration --version\n'
            '4. Run: ./hik_calibration list\n'
            '5. Run: ./hik_calibration capture --input=data/session01\n'
            '6. Run: ./hik_calibration calibrate --input=data/session01 --output=results/session01.yaml\n'
            'Print boards/a4_circles_10x7.pdf on landscape A4 at actual size / 100%.\n'
            'Read README.md and docs/hardware-testing.md before collecting data.\n'
            'For a nonstandard SDK location: HIK_SDK_ROOT=/your/MVS ./hik_calibration list\n')
        if list(root.rglob('*.so*')):
            raise RuntimeError('Release must not contain vendor/shared libraries')
        shutil.make_archive(str(output / name), 'gztar', root_dir=temporary, base_dir=name)
    checksum.write_text(f'{hashlib.sha256(archive.read_bytes()).hexdigest()}  {archive.name}\n')
    print(f'Created {archive}\nCreated {checksum}')


if __name__ == '__main__':
    main()
