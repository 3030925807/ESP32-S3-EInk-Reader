"""Portable host checks. No serial connections, physical SD card or display."""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
TESTS = ROOT / "tests"
CORE = ROOT / "firmware/Reader"
BUILD = ROOT / "build"
sys.path.insert(0, str(ROOT / "scripts"))
from prepare_reader_book import book_parts, indexer, prepare
from reader_font_index import compact_index


def compile_test(folder, name, link_reader=True):
    exe = folder / (name + (".exe" if os.name == "nt" else ""))
    includes = [folder, CORE, CORE / "refresh", ROOT / "libraries/AdcButtons/src",
                ROOT / "libraries/TxtLayoutMetrics/src"]
    sources = [TESTS / (name + ".cpp")]
    if link_reader:
        sources.extend(CORE / (n + ".cpp") for n in ("navigation", "storage", "volume"))
    flags = ["-static"] if os.name == "nt" else []
    subprocess.run([os.environ.get("CXX", "g++"), "-std=c++14", "-O2", *flags,
                    *("-I" + str(p) for p in includes), *sources, "-o", exe], check=True)
    return exe


def check_transport(folder):
    # Test the actual vendor converter against the four-plane Reader implementation.
    lut = (ROOT / "third_party/epdiy2/src/output_common/lut.c").read_text(encoding="utf-8")
    pieces = []
    for signature in ("static inline uint8_t IRAM_ATTR lookup_difference_pair_nop_unchanged(",
                      "void IRAM_ATTR calc_epd_input_1ppB_64k_optimized(",
                      "static void IRAM_ATTR waveform_lut_64k("):
        begin = lut.index(signature)
        pieces.append(lut[begin:lut.index("\n}", begin) + 2])
    (folder / "conversion.inc").write_text("\n".join(pieces), encoding="utf-8")
    subprocess.run([compile_test(folder, "check_zero_phases", False)], check=True)


def demo(folder, fonts):
    import numpy as np
    from PIL import Image

    engine = indexer()
    card = folder / "card"
    (card / "reader").mkdir(parents=True)
    for name in ("font.bin", "kai.bin"):
        target = card / "reader" / name
        shutil.copyfile(fonts / name, target)
        packed = compact_index(target.read_bytes())
        assert packed and packed[:4] == b"RFI1"
        Path(str(target) + ".rfi").write_bytes(packed)
    for source in sorted((ROOT / "examples").glob("*.txt")):
        packed = prepare(source, fonts / "font.bin", card / "books", engine)
        raw = packed.read_bytes()
        body, toc, size = book_parts(raw)
        assert body[:size] == source.read_bytes() and len(toc) > 16
        try:
            book_parts(raw[:-1] + bytes([raw[-1] ^ 1]))
        except ValueError:
            pass
        else:
            raise AssertionError("Damaged RB02 footer accepted")

    def run(commands):
        result = subprocess.run([engine, "card"], input=commands, cwd=folder,
                                encoding="utf-8", stdout=subprocess.PIPE, check=True)
        return result.stdout

    commands = ("dump shelf.raw\nselect\nindex-source\ndump page.raw\naudit\n"
                "down\nup\nselect\ndump menu.raw\ndown\nselect\nselect\nselect\ndump toc.raw\n"
                "down\nselect\nquit\n")
    output = run(commands)
    assert "embedded" in output and "AUDIT " in output and "@ contents" in output, output
    assert "@ reading 2 " in output and "@ reading 1 " in output, output
    assert "第二章" in output and output.split("@ reading ")[-1].startswith("2 "), output

    def pages(commands):
        return [int(line.split()[2]) for line in run(commands + "quit\n").splitlines()
                if line.startswith("@ reading ")]

    # Reopen after jumping. The saved return point is consumed only by a confirmed return.
    assert pages("select\nselect\ndown\ndown\nselect\n") == [2, 1]
    assert pages("select\nunconfirmed\ndown\n") == [1, 2]
    assert pages("select\nup\n") == [1]  # unacknowledged turn did not advance storage
    assert pages("up\nselect\ndown\ndown\n") == [1, 2]  # wrap to second title, stop at EOF
    assert pages("select\n") == [1]
    assert pages("down\nselect\n") == [2]
    print("PASS chapter jump and return across reopen, progress isolation and unconfirmed turn")
    preview = BUILD / "preview"
    preview.mkdir(exist_ok=True)
    for name in ("shelf", "page", "menu", "toc"):
        frame = np.fromfile(folder / (name + ".raw"), np.uint8).reshape(1404, 936)
        pixels = np.stack((frame & 15, frame >> 4), axis=2).reshape(1404, 1872)
        Image.fromarray(np.rot90(pixels, -1) * 17).convert("1").save(preview / (name + ".png"))
    print("PASS book round trip, footer corruption, navigation and framebuffer dumps")

    # Expand the original material for multi-page lookahead and cancellation cases.
    for source in (ROOT / "examples").glob("*.txt"):
        long_book = folder / source.name
        long_book.write_bytes(source.read_bytes() * 12)
        prepare(long_book, fonts / "font.bin", card / "books", engine)
    for case in ("test_reader_prefetch", "test_reader_slow_cache"):
        subprocess.run([compile_test(folder, case), "card"], cwd=folder, check=True)


def main():
    if not __debug__:
        raise RuntimeError("These checks need Python assertions enabled")
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--fonts", type=Path, help="directory containing font.bin and kai.bin")
    args = parser.parse_args()
    BUILD.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(dir=BUILD) as tmp:
        folder = Path(tmp)
        subprocess.run([sys.executable, TESTS / "test_reader_light_sleep.py"], check=True)
        subprocess.run([compile_test(folder, "test_reader_manual_refresh", False)], check=True)
        check_transport(folder)
        if args.fonts:
            demo(folder, args.fonts.resolve())


if __name__ == "__main__":
    main()
