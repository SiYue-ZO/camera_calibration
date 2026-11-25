#!/usr/bin/env python3
"""Generate a physical-size A4 symmetric-circle target; Python standard library only."""

import argparse
import json
import math
from pathlib import Path
import struct
import zlib


PAGE_W, PAGE_H = 297.0, 210.0  # A4 landscape, millimetres


def geometry(config):
    cols, rows = config["pattern_cols"], config["pattern_rows"]
    spacing, diameter = config["center_distance_mm"], config["circle_diameter_mm"]
    if (type(cols) is not int or type(rows) is not int or not 3 <= cols <= 100
            or not 3 <= rows <= 100):
        raise ValueError("pattern_cols and pattern_rows must be integers in [3, 100]")
    if not all(isinstance(v, (int, float)) and not isinstance(v, bool) and math.isfinite(v)
               for v in (spacing, diameter)) or not 0 < diameter < spacing:
        raise ValueError("Require finite 0 < circle_diameter_mm < center_distance_mm")
    width, height = (cols - 1) * spacing + diameter, (rows - 1) * spacing + diameter
    if width > PAGE_W - 30 or height > PAGE_H - 42:
        raise ValueError("Board does not fit A4 with safe margins/scale labels; reduce spacing or diameter")
    x0 = (PAGE_W - (cols - 1) * spacing) / 2
    y0 = (PAGE_H - (rows - 1) * spacing) / 2
    centers = [(x0 + col * spacing, y0 + row * spacing)
               for row in range(rows) for col in range(cols)]
    return centers, diameter / 2


def captions(config):
    return [
        (15, 10, 3.0,
         f"SYMMETRIC CIRCLES | {config['pattern_cols']} x {config['pattern_rows']} | "
         f"pitch {config['center_distance_mm']:g} mm | diameter {config['circle_diameter_mm']:g} mm"),
        (15, 16, 2.8, "A4 LANDSCAPE 297 x 210 mm | Print ACTUAL SIZE / 100% | Disable Fit to Page"),
        (15, 201, 2.8, "Check the 100 mm line with a ruler before calibration. Keep the sheet flat."),
        (55, 196, 2.8, "100 mm"),
    ]


def svg_document(config, centers, radius):
    lines = [f'<svg xmlns="http://www.w3.org/2000/svg" width="{PAGE_W:g}mm" '
             f'height="{PAGE_H:g}mm" viewBox="0 0 {PAGE_W:g} {PAGE_H:g}">',
             '<rect width="297" height="210" fill="white"/>', '<g fill="black">']
    lines.extend(f'<circle cx="{x:.6f}" cy="{y:.6f}" r="{radius:.6f}"/>' for x, y in centers)
    lines.append('</g>')
    for x, y, size, text in captions(config):
        lines.append(f'<text x="{x}" y="{y}" font-family="sans-serif" '
                     f'font-size="{size}" fill="black">{text}</text>')
    lines += ['<path d="M 15 190 H 115 M 15 187 V 193 M 115 187 V 193" '
              'stroke="black" stroke-width="0.25" fill="none"/>', '</svg>']
    return '\n'.join(lines) + '\n'


def pdf_document(config, centers, radius):
    """Small vector PDF writer. Coordinates are in mm with a top-left origin."""
    scale = 72 / 25.4
    path = [f"q {scale:.10f} 0 0 {-scale:.10f} 0 {PAGE_H * scale:.10f} cm", "0 g"]
    k = 0.5522847498307936
    for x, y in centers:
        r, c = radius, radius * k
        path.extend([
            f"{x+r:.8f} {y:.8f} m",
            f"{x+r:.8f} {y+c:.8f} {x+c:.8f} {y+r:.8f} {x:.8f} {y+r:.8f} c",
            f"{x-c:.8f} {y+r:.8f} {x-r:.8f} {y+c:.8f} {x-r:.8f} {y:.8f} c",
            f"{x-r:.8f} {y-c:.8f} {x-c:.8f} {y-r:.8f} {x:.8f} {y-r:.8f} c",
            f"{x+c:.8f} {y-r:.8f} {x+r:.8f} {y-c:.8f} {x+r:.8f} {y:.8f} c f",
        ])
    path.append("0.25 w 15 190 m 115 190 l 15 187 m 15 193 l 115 187 m 115 193 l S")
    for x, y, size, text in captions(config):
        escaped = text.replace('\\', '\\\\').replace('(', '\\(').replace(')', '\\)')
        path.append(f"BT /F1 {size} Tf 1 0 0 -1 {x} {y} Tm ({escaped}) Tj ET")
    path.append("Q")
    stream = '\n'.join(path).encode('ascii')
    objects = [
        b'<< /Type /Catalog /Pages 2 0 R >>',
        b'<< /Type /Pages /Kids [3 0 R] /Count 1 >>',
        (f'<< /Type /Page /Parent 2 0 R /MediaBox [0 0 {PAGE_W*scale:.8f} {PAGE_H*scale:.8f}] '
         '/Resources << /Font << /F1 4 0 R >> >> /Contents 5 0 R >>').encode('ascii'),
        b'<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>',
        f'<< /Length {len(stream)} >>\nstream\n'.encode('ascii') + stream + b'\nendstream',
    ]
    output = bytearray(b'%PDF-1.4\n%\xe2\xe3\xcf\xd3\n')
    offsets = [0]
    for index, obj in enumerate(objects, 1):
        offsets.append(len(output))
        output.extend(f'{index} 0 obj\n'.encode('ascii') + obj + b'\nendobj\n')
    xref = len(output)
    output.extend(f'xref\n0 {len(objects)+1}\n0000000000 65535 f \n'.encode('ascii'))
    for offset in offsets[1:]:
        output.extend(f'{offset:010d} 00000 n \n'.encode('ascii'))
    output.extend((f'trailer\n<< /Size {len(objects)+1} /Root 1 0 R >>\nstartxref\n'
                   f'{xref}\n%%EOF\n').encode('ascii'))
    return output


def png_document(centers, radius, dpi):
    """Grayscale raster with DPI metadata, circles and the same 100 mm ruler."""
    pixels_per_mm = dpi / 25.4
    width, height = round(PAGE_W * pixels_per_mm), round(PAGE_H * pixels_per_mm)
    pixels = bytearray(b'\xff') * (width * height)
    # Sample pixel centres; anti-alias only the narrow circle boundary.
    for x_mm, y_mm in centers:
        cx, cy, r = x_mm * pixels_per_mm, y_mm * pixels_per_mm, radius * pixels_per_mm
        for y in range(max(0, math.floor(cy-r-1)), min(height, math.ceil(cy+r+1))):
            dy = y + 0.5 - cy
            if abs(dy) > r + 0.5:
                continue
            span = math.sqrt(max(0, (r + 0.5)**2 - dy**2))
            for x in range(max(0, math.floor(cx-span)), min(width, math.ceil(cx+span))):
                distance = math.hypot(x + 0.5 - cx, dy)
                pixels[y * width + x] = round(255 * max(0, min(1, distance - r + 0.5)))

    def rectangle(x0, y0, x1, y1):
        left, top = round(x0*pixels_per_mm), round(y0*pixels_per_mm)
        right, bottom = round(x1*pixels_per_mm), round(y1*pixels_per_mm)
        for y in range(top, max(top+1, bottom)):
            pixels[y*width+left:y*width+max(left+1, right)] = b'\0' * max(1, right-left)

    rectangle(15, 189.875, 115, 190.125)
    rectangle(14.875, 187, 15.125, 193)
    rectangle(114.875, 187, 115.125, 193)

    def chunk(kind, data):
        return (struct.pack('>I', len(data)) + kind + data
                + struct.pack('>I', zlib.crc32(kind+data) & 0xffffffff))

    compressor = zlib.compressobj(9)
    compressed = bytearray()
    for y in range(height):
        compressed.extend(compressor.compress(b'\0' + pixels[y*width:(y+1)*width]))
    compressed.extend(compressor.flush())
    ppm = round(dpi / 0.0254)
    return (b'\x89PNG\r\n\x1a\n'
            + chunk(b'IHDR', struct.pack('>IIBBBBB', width, height, 8, 0, 0, 0, 0))
            + chunk(b'pHYs', struct.pack('>IIB', ppm, ppm, 1))
            + chunk(b'tEXt', b'Description\0A4 landscape. Print actual size / 100%. Ruler: 100 mm.')
            + chunk(b'IDAT', bytes(compressed)) + chunk(b'IEND', b''))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--config', type=Path, default=Path(__file__).with_name('config.json'))
    parser.add_argument('--output-dir', type=Path, default=Path(__file__).with_name('boards'))
    parser.add_argument('--dpi', type=int, default=300, help='PNG resolution (100..600); PDF/SVG are vector')
    args = parser.parse_args()
    try:
        if not 100 <= args.dpi <= 600:
            raise ValueError('dpi must be in [100, 600]')
        config = json.loads(args.config.read_text(encoding='utf-8'))
        centers, radius = geometry(config)
        args.output_dir.mkdir(parents=True, exist_ok=True)
        stem = f"a4_circles_{config['pattern_cols']}x{config['pattern_rows']}"
        (args.output_dir / f'{stem}.svg').write_text(svg_document(config, centers, radius), encoding='utf-8')
        (args.output_dir / f'{stem}.pdf').write_bytes(pdf_document(config, centers, radius))
        (args.output_dir / f'{stem}.png').write_bytes(png_document(centers, radius, args.dpi))
        metadata = {key: config[key] for key in ('pattern_cols', 'pattern_rows',
                                                'center_distance_mm', 'circle_diameter_mm')}
        metadata.update(page_width_mm=PAGE_W, page_height_mm=PAGE_H,
                        png_dpi=args.dpi, ruler_length_mm=100, circle_centers_mm=centers)
        (args.output_dir / f'{stem}.json').write_text(json.dumps(metadata, indent=2)+'\n', encoding='utf-8')
        print(f'Generated PDF, SVG, PNG and geometry JSON: {args.output_dir / stem}')
        print('Print the PDF on A4 LANDSCAPE at ACTUAL SIZE / 100%; disable Fit to Page.')
        print('Measure the 100 mm ruler and centre spacing, then mount the sheet on a flat rigid board.')
    except (OSError, ValueError, KeyError, TypeError) as error:
        parser.exit(1, f'Error: {error}\n')


if __name__ == '__main__':
    main()
