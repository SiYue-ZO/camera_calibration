#!/usr/bin/env python3
"""Hardware-free end-to-end checks: print geometry, detection, and camera recovery."""

import argparse
import json
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET


def run(command, expected=0, contains=None):
    result = subprocess.run([str(x) for x in command], stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, text=True, timeout=180)
    if result.returncode != expected or (contains and contains not in result.stdout):
        raise AssertionError(f'Command: {command}\nCode: {result.returncode}\n{result.stdout}')
    return result.stdout


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--binary', type=Path, required=True)
    parser.add_argument('--synthetic', type=Path, required=True)
    parser.add_argument('--source', type=Path, required=True)
    args = parser.parse_args()
    config = args.source / 'config.json'
    with tempfile.TemporaryDirectory(prefix='hik-calibration-test-') as temp:
        root = Path(temp)
        boards = root / 'boards'
        run([sys.executable, args.source / 'generate_board.py', '--output-dir', boards])
        stem = boards / 'a4_circles_10x7'
        svg = ET.parse(stem.with_suffix('.svg')).getroot()
        assert svg.attrib['width'] == '297mm' and svg.attrib['height'] == '210mm'
        circles = svg.findall('{http://www.w3.org/2000/svg}g/{http://www.w3.org/2000/svg}circle')
        assert len(circles) == 70
        assert float(circles[1].attrib['cx']) - float(circles[0].attrib['cx']) == 25
        assert float(circles[0].attrib['r']) == 6
        pdf = stem.with_suffix('.pdf').read_bytes()
        box = re.search(rb'/MediaBox \[0 0 ([\d.]+) ([\d.]+)\]', pdf)
        assert abs(float(box[1]) * 25.4 / 72 - 297) < 1e-6
        assert abs(float(box[2]) * 25.4 / 72 - 210) < 1e-6
        png = stem.with_suffix('.png').read_bytes()
        assert struct.unpack('>II', png[16:24]) == (3508, 2480)
        run([args.synthetic, 'detect', stem.with_suffix('.png'), config])

        # Configurable board geometry must work in both generation and detection.
        custom = json.loads(config.read_text())
        custom.update(pattern_cols=8, pattern_rows=5, center_distance_mm=28, circle_diameter_mm=13)
        custom_path = root / 'custom.json'
        custom_path.write_text(json.dumps(custom))
        run([sys.executable, args.source / 'generate_board.py', '--config', custom_path,
             '--output-dir', boards])
        run([args.synthetic, 'detect', boards / 'a4_circles_8x5.png', custom_path])
        custom['center_distance_mm'] = 40
        custom_path.write_text(json.dumps(custom))
        run([sys.executable, args.source / 'generate_board.py', '--config', custom_path,
             '--output-dir', boards], expected=1, contains='does not fit A4')

        images = root / 'images'
        run([args.synthetic, 'generate', images])
        result = root / 'result.yaml'
        output = run([args.binary, 'calibrate', f'--config={config}', f'--input={images}',
                      f'--output={result}'])
        assert 'Valid views: 24/24' in output, output
        rms = float(re.search(r'RMS error: ([\d.]+)', output)[1])
        assert rms < 0.5, output
        run([args.synthetic, 'verify', result])
        assert (root / 'result_undistorted.png').is_file()
        assert '!!opencv-matrix' not in result.read_text()
        run([args.binary, 'calibrate', f'--config={config}', f'--input={images}',
             f'--output={result}'], expected=1, contains='already exists')

        # The real capture metadata must prevent accidental board-config changes.
        metadata = dict(json.loads(config.read_text()))
        metadata['center_distance_mm'] = 24
        (images / 'capture.json').write_text(json.dumps(metadata))
        run([args.binary, 'calibrate', f'--config={config}', f'--input={images}',
             f'--output={root / "wrong_board.yaml"}'], expected=1,
            contains='Board configuration differs')

        empty = root / 'empty'
        empty.mkdir()
        run([args.binary, 'calibrate', f'--config={config}', f'--input={empty}',
             f'--output={root / "empty.yaml"}'], expected=1, contains='No input images')
        shutil.copy(stem.with_suffix('.png'), empty / 'single.png')
        run([args.binary, 'calibrate', f'--config={config}', f'--input={empty}',
             f'--output={root / "few.yaml"}'], expected=1, contains='Only 1 valid views')
        run([args.synthetic, 'resize', empty / 'single.png', empty / 'smaller.png'])
        run([args.binary, 'calibrate', f'--config={config}', f'--input={empty}',
             f'--output={root / "mixed.yaml"}'], expected=1, contains='Mixed image resolutions')
        print(f'PASS: printable targets, detection, 24-view intrinsic recovery (RMS {rms:.4f}px), '
              'result reload, and error handling')


if __name__ == '__main__':
    main()
