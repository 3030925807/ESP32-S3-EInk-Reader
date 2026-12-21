"""Decode Reader Q38 evidence in a saved NVS image. Never connects to a device."""
import argparse
import json
import struct
import zlib
from pathlib import Path

from nvs_records import PAGE_SIZE, blob_payload, page_items
from nvs_records import crc32 as nvs_crc, item_crc


POINTS = {1: "before_draw", 2: "drive_check", 3: "frame_checksum"}
COUNTERS = ("draw_error", "render_error", "watchdog", "phase", "lcd_starts", "vsync",
            "completed", "prefill_timeouts", "empty0", "empty1",
            "first_empty_phase", "first_empty_line", "first_empty_queue")


def decode_words(raw, count, magic):
    if len(raw) != 4 * count:
        raise ValueError("wrong record size")
    words = struct.unpack(f"<{count}I", raw)
    if words[0] != magic or words[-1] != zlib.crc32(raw[:-4]):
        raise ValueError("record signature or CRC mismatch")
    return words


def read_snapshot(raw):
    if len(raw) != 0x6000:
        raise ValueError("expected a 24 KiB NVS partition")
    items = []
    for number in range(len(raw) // PAGE_SIZE):
        header = raw[number * PAGE_SIZE:number * PAGE_SIZE + 32]
        state, = struct.unpack_from("<I", header)
        if state == 0xFFFFFFFF:
            continue
        header_crc, = struct.unpack_from("<I", header, 28)
        if state not in (0xFFFFFFFE, 0xFFFFFFFC, 0xFFFFFFF8) or nvs_crc(header[4:28]) != header_crc:
            raise ValueError(f"invalid NVS page {number}")
        for item in page_items(raw, number)[3]:
            if item_crc(item["data"]) != int.from_bytes(item["data"][4:8], "little"):
                raise ValueError(f"invalid NVS item on page {number}, slot {item['slot']}")
            items.append(item)
    namespaces = {i["data"][24] for i in items
                  if i["namespace"] == 0 and i["key"] == "reader_ui_v1" and i["type"] == 1}
    if len(namespaces) != 1:
        raise ValueError("Reader namespace missing or ambiguous")
    ns = namespaces.pop()

    def committed_blob(key):
        entries = [i for i in items if i["namespace"] == ns and i["key"] == key]
        indices = [i for i in entries if i["type"] == 0x48]
        if not indices:
            return None  # A DATA chunk alone has not been committed.
        latest = max(indices, key=lambda i: (i["page_sequence"], i["slot"]))
        chunks = [i for i in entries if i["type"] == 0x42 and
                  ((i["chunk"] - latest["chunk_start"]) & 255) < latest["chunks"]]
        for chunk in chunks:
            if nvs_crc(chunk["payload"]) != int.from_bytes(chunk["data"][28:32], "little"):
                raise ValueError(f"invalid {key} chunk CRC")
        return blob_payload([latest, *chunks], ns, key)

    display = decode_words(committed_blob("display") or b"", 15, 0x31524955)
    if not display[1] or not display[2] or display[3] not in range(1, 6) or (display[4] & 255) > 3 or (display[4] >> 8) > 6:
        raise ValueError("invalid Reader display journal")
    result = {"display": {"seq": display[1], "stage": display[3], "frame": f"{display[5]:08X}",
                          "offset": display[9]}, "status": "no_committed_fault"}
    data = committed_blob("q38_fault")
    if data is None:
        return result
    fault = decode_words(data, 21, 0x31463351)
    if not fault[1] or not fault[2] or fault[5] not in POINTS:
        raise ValueError("invalid Q38 fault record")
    matched = display[3] == 1 and fault[1:5] == (display[1], display[2], display[5], display[-1])
    result["status"] = "matches_active_turn" if matched else "not_current_active_turn"
    result["fault"] = dict(seq=fault[1], nonce=f"{fault[2]:08X}", target_frame=f"{fault[3]:08X}",
                           active_crc=f"{fault[4]:08X}", point=POINTS[fault[5]])
    result["fault"].update({k: None if v == 0xFFFFFFFF else v for k, v in zip(COUNTERS, fault[6:19])})
    if fault[5] == 3:
        result["fault"]["actual_frame"] = f"{fault[19]:08X}"
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("snapshot", type=Path)
    args = parser.parse_args()
    try:
        print(json.dumps(read_snapshot(args.snapshot.read_bytes()), indent=2))
    except (OSError, ValueError) as error:
        parser.exit(1, f"Cannot decode snapshot: {error}\n")
