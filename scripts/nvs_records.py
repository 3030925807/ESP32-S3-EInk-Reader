"""Read-only ESP-IDF 4.4.7 NVS record helpers."""
import binascii
import collections
import struct

PAGE_SIZE = 4096
ENTRY_SIZE = 32
ENTRY_COUNT = 126
DATA_OFFSET = 64


def item_at(page, slot):
    data = page[DATA_OFFSET + slot * ENTRY_SIZE:DATA_OFFSET + (slot + 1) * ENTRY_SIZE]
    key = data[8:24].split(b"\0", 1)[0].decode("ascii", errors="replace")
    return {"namespace": data[0], "type": data[1], "span": data[2],
            "chunk": data[3], "key": key, "data": data, "slot": slot}


def page_items(raw, number):
    page = raw[number * PAGE_SIZE:(number + 1) * PAGE_SIZE]
    state, sequence = struct.unpack_from("<II", page)
    bitmap = int.from_bytes(page[32:64], "little")
    states = [(bitmap >> (2 * slot)) & 3 for slot in range(ENTRY_COUNT)]
    items = []
    slot = 0
    while slot < ENTRY_COUNT:
        if states[slot] != 2:
            slot += 1
            continue
        item = item_at(page, slot)
        if not 1 <= item["span"] <= ENTRY_COUNT - slot:
            raise ValueError(f"page {number} slot {slot}: invalid item span")
        item.update(page=number, page_sequence=sequence)
        if item["type"] == 0x42:
            size = struct.unpack_from("<H", item["data"], 24)[0]
            first = DATA_OFFSET + (slot + 1) * ENTRY_SIZE
            item["payload"] = page[first:first + size]
            item["size"] = size
        elif item["type"] == 0x48:
            item["size"] = struct.unpack_from("<I", item["data"], 24)[0]
            item["chunks"] = item["data"][28]
            item["chunk_start"] = item["data"][29]
        items.append(item)
        slot += item["span"]
    counts = collections.Counter(states)
    return state, sequence, counts, items


def blob_payload(items, namespace, key):
    indices = [i for i in items if i["namespace"] == namespace and
               i["key"] == key and i["type"] == 0x48]
    if len(indices) != 1:
        raise ValueError(f"expected exactly one live BLOB_IDX for {key}")
    index = indices[0]
    chunks = []
    for number in range(index["chunks"]):
        matching = [i for i in items if i["namespace"] == namespace and
                    i["key"] == key and i["type"] == 0x42 and
                    i["chunk"] == (index["chunk_start"] + number) & 0xFF]
        if len(matching) != 1:
            raise ValueError(f"missing or duplicate chunk {number} for {key}")
        chunks.append(matching[0]["payload"])
    payload = b"".join(chunks)
    if len(payload) != index["size"]:
        raise ValueError(f"wrong payload size for {key}")
    return payload


def crc32(data: bytes) -> int:
    return binascii.crc32(data, 0xFFFFFFFF) & 0xFFFFFFFF


def item_crc(raw: bytes) -> int:
    return crc32(raw[:4] + raw[8:32])
