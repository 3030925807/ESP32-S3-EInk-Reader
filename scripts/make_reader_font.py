"""Build the random-access SD font from Noto Sans SC, using the tested 32 pt metrics."""

import argparse
import ctypes
import os
import struct
import tempfile
import zlib
from pathlib import Path

import freetype
import numpy as np
from PIL import Image


def build(source, output, match_spacing=None, license_file=None):
    advances = {}
    if match_spacing:
        with match_spacing.open("rb") as f:
            magic, count, _, checksum = struct.unpack("<4sIII", f.read(16))
            records = f.read(16*count)
            if magic != b"RF02" or zlib.crc32(records) != checksum:
                raise ValueError("Invalid base reader font")
            advances = {g[0]:g[6] for g in struct.iter_unpack("<IIBBbbHH",records)}
    face = freetype.Face(str(source))
    face.set_char_size(32 << 6, 32 << 6, 150, 150)
    output.parent.mkdir(parents=True, exist_ok=True)
    table = bytearray()
    with tempfile.TemporaryFile() as pixels, tempfile.NamedTemporaryFile(
        dir=output.parent, delete=False
    ) as staging:
        temp = Path(staging.name)
        try:
            if license_file:
                pixels.write(license_file.read_bytes()+b"\n")
            for code, glyph_index in face.get_chars():
                if not glyph_index or (match_spacing and code not in advances):
                    continue
                face.load_glyph(glyph_index, freetype.FT_LOAD_RENDER)
                slot = face.glyph
                bm = slot.bitmap
                bitmap = b""
                width, left, advance = bm.width, slot.bitmap_left, slot.advance.x >> 6
                cell = advances.get(code, advance)
                if bm.width and bm.rows:
                    raw = ctypes.string_at(bm._FT_Bitmap.buffer, bm.pitch * bm.rows)
                    grey = np.frombuffer(raw, np.uint8).reshape(bm.rows, bm.pitch)
                    grey = grey[:, :bm.width]
                    if match_spacing and cell:
                        if width > cell:
                            width = cell
                            grey = np.asarray(Image.fromarray(grey).resize((width,bm.rows), Image.Resampling.LANCZOS))
                        left = max(0,min(cell-width,left+(cell-advance)//2))
                    bitmap = np.packbits(grey >= 128, axis=1).tobytes()
                table.extend(struct.pack("<IIBBbbHH", code, pixels.tell(), width,
                                         bm.rows, left, slot.bitmap_top,
                                         cell, zlib.crc32(bitmap) & 0xffff))
                pixels.write(bitmap)
            staging.write(struct.pack("<4sIII", b"RF02", len(table)//16,
                                      pixels.tell(), zlib.crc32(table)))
            staging.write(table)
            pixels.seek(0)
            while chunk := pixels.read(65536):
                staging.write(chunk)
            staging.flush()
            os.fsync(staging.fileno())
        except BaseException:
            staging.close()
            temp.unlink(missing_ok=True)
            raise
    os.replace(temp, output)
    print(f"{len(table)//16} glyphs, {output.stat().st_size} bytes")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--match-spacing",type=Path,help="fit the alternate face to this RF02 font's advances")
    parser.add_argument("--license-file",type=Path,help="include the font license in the bitmap payload")
    args = parser.parse_args()
    build(args.source, args.output, args.match_spacing, args.license_file)
