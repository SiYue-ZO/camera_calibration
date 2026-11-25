#!/usr/bin/env python3
"""Exercise the actual extracted download package, including its launcher."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--archive', type=Path, required=True)
    parser.add_argument('--synthetic', type=Path, required=True)
    parser.add_argument('--sdk-library-dir', type=Path, required=True)
    args = parser.parse_args()
    archive = args.archive.resolve()
    source = Path(__file__).resolve().parents[1]
    checksum = Path(str(archive) + '.sha256').read_text().split()[0]
    assert hashlib.sha256(archive.read_bytes()).hexdigest() == checksum
    with tempfile.TemporaryDirectory(prefix='hik-extracted-package-') as temporary:
        # The path intentionally contains spaces to exercise launcher path quoting.
        destination = Path(temporary) / 'downloaded package'
        destination.mkdir()
        subprocess.run(['tar', '-xzf', str(archive), '-C', str(destination)], check=True)
        root, = destination.iterdir()
        manifest = json.loads((root / 'build-info.json').read_text())
        assert manifest['camera_enabled'] and not manifest['mvs_sdk_bundled']
        assert hashlib.sha256((root / 'bin/hik_calibration').read_bytes()).hexdigest() == manifest['binary_sha256']
        assert not list(root.rglob('*.so*'))
        dynamic = subprocess.check_output(['readelf', '-d', str(root / 'bin/hik_calibration')], text=True)
        assert '.vendor' not in dynamic and '/home/' not in dynamic, dynamic
        assert (root / 'boards/a4_circles_10x7.pdf').is_file()
        packages = (root / 'runtime-packages.txt').read_text().splitlines()
        assert packages and all('-dev' not in package for package in packages)
        subprocess.run(['bash', '-n', str(root / 'install-dependencies.sh')], check=True)
        env = dict(os.environ)
        env['LD_LIBRARY_PATH'] = str(args.sdk_library_dir.resolve())
        version = subprocess.check_output([str(root / 'hik_calibration'), '--version'],
                                          cwd=root, env=env, text=True)
        assert 'Hikrobot camera support enabled' in version, version
        # Test both the library override and the normal SDK-root discovery path.
        sdk = destination / 'test-sdk'
        (sdk / 'lib').mkdir(parents=True)
        (sdk / 'lib/64').symlink_to(args.sdk_library_dir.resolve(), target_is_directory=True)
        root_env = dict(os.environ)
        root_env.pop('LD_LIBRARY_PATH', None)
        root_env['HIK_SDK_ROOT'] = str(sdk)
        subprocess.run([str(root / 'hik_calibration'), '--help'], cwd=root, env=root_env,
                       stdout=subprocess.DEVNULL, check=True)
        subprocess.run([sys.executable, str(source / 'tests/test_workflow.py'),
                        '--binary', str(root / 'hik_calibration'),
                        '--synthetic', str(args.synthetic.resolve()), '--source', str(root)],
                       cwd=root, env=env, check=True)
        print('PASS: extracted release, SDK discovery, runtime dependencies, checksums, and calibration')


if __name__ == '__main__':
    main()
