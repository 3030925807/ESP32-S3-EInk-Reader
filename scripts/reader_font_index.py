"""Build the Reader's optional lossless RFI1 companion for an RF02 font."""
import struct
import zlib


def compact_index(font):
    magic, count, bitmap_size, checksum = struct.unpack_from("<4sIII", font)
    end = 16 + count * 16
    table = memoryview(font)[16:end]
    if (magic != b"RF02" or not 0 < count <= 0x110000 or len(font) != end + bitmap_size
            or zlib.crc32(table) != checksum):
        raise ValueError("invalid RF02 font")
    runs, exceptions, metrics = [], [], {}
    records = bytearray()
    previous_code, expected_offset = -2, 0
    for index, (code, offset, shape, crc) in enumerate(struct.iter_unpack("<II6sH", table)):
        width, height = shape[:2]
        if code <= previous_code or code > 0x10ffff:
            raise ValueError("invalid codepoint order")
        if code != previous_code + 1:
            runs.append([code, 0])
        runs[-1][1] += 1
        previous_code = code
        if offset != expected_offset:
            exceptions.append((index, offset))
        expected_offset = offset + ((width + 7) // 8) * height
        if expected_offset > bitmap_size:
            raise ValueError("glyph outside bitmap")
        metric = metrics.setdefault(shape, len(metrics))
        if metric > 65535:
            return None
        records.extend(struct.pack("<HH", metric, crc))
    size = 28 + 8 * (len(runs) + len(exceptions)) + 6 * len(metrics) + len(records)
    if size >= len(table) or size > 512 * 1024:
        return None
    header = struct.pack("<4s6I", b"RFI1", count, bitmap_size, checksum, len(runs), len(metrics), len(exceptions))
    return (header + b"".join(struct.pack("<II", *pair) for pair in runs + exceptions)
            + b"".join(metrics) + records)
