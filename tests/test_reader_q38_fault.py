"""Run with the ESP-IDF 4.4.7 Python environment. Generates NVS fixtures without hardware."""
import os
import struct
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
from read_reader_q38_fault import read_snapshot


def sealed(words):
    body = struct.pack(f"<{len(words)}I", *words)
    return body + struct.pack("<I", zlib.crc32(body))


def run(generator, folder):
    display = sealed([0x31524955, 99, 4, 1, 1, 0x1234, 1, 2, 3, 132, 0, 0, 1, 0])
    active_crc, = struct.unpack_from("<I", display, len(display) - 4)
    fields = [0x31463351, 99, 4, 0x1234, active_crc, 2, 0x400, 0x400, 0,
              0, 1, 1, 0, 0, 0, 1, 0, 1135, 1, 0xFFFFFFFF]

    def partition(fault=None):
        rows = ["key,type,encoding,value", "reader_ui_v1,namespace,,",
                "display,data,hex2bin," + display.hex()]
        if fault is not None:
            rows.append("q38_fault,data,hex2bin," + fault.hex())
        (folder / "values.csv").write_text("\n".join(rows)+"\n", encoding="ascii")
        subprocess.run([sys.executable, str(generator), "generate", "values.csv", "test.bin", "0x6000"],
                       cwd=folder, check=True, stdout=subprocess.DEVNULL)
        return read_snapshot((folder / "test.bin").read_bytes())

    assert partition()["status"] == "no_committed_fault"
    result = partition(sealed(fields))
    assert result["status"] == "matches_active_turn"
    assert (result["fault"]["first_empty_phase"], result["fault"]["first_empty_line"]) == (0, 1135)
    fields[2] += 1
    assert partition(sealed(fields))["status"] == "not_current_active_turn"
    damaged = bytearray(sealed(fields))
    damaged[-1] ^= 1
    try:
        partition(damaged)
    except ValueError as error:
        assert "CRC mismatch" in str(error)
    else:
        raise AssertionError("accepted corrupted Q38 evidence")


if __name__ == "__main__":
    idf = Path(os.environ.get("IDF_PATH", Path.home() / "esp/esp-idf-v4.4.7"))
    with tempfile.TemporaryDirectory() as temp:
        run(idf / "components/nvs_flash/nvs_partition_generator/nvs_partition_gen.py", Path(temp))
    print("PASS: ESP-IDF NVS images, missing/current/stale/corrupt evidence")
