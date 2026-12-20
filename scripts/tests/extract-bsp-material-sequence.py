"""Extract material slots and surface order for the production cache fixture.

Map data stays in ignored build output; no map assets are added to the repository.
"""
import argparse
import json
from pathlib import Path
import struct
import zipfile


def extract(pk3_path, map_name, output):
    with zipfile.ZipFile(pk3_path) as archive:
        data = archive.read(f"maps/{map_name}.bsp")
    magic, version = struct.unpack_from("<4sI", data)
    if magic != b"IBSP" or version not in (46, 47):
        raise ValueError("Fixture extraction requires an IBSP 46/47 map")
    lumps = []
    for index, size in ((1, 72), (13, 104)):
        offset, length = struct.unpack_from("<II", data, 8 + index * 8)
        if offset + length > len(data) or length % size:
            raise ValueError(f"Invalid BSP lump {index}")
        lumps.append(data[offset:offset + length])
    materials, surfaces = lumps
    count = len(materials) // 72
    indexes = [struct.unpack_from("<i", surfaces, offset)[0]
               for offset in range(0, len(surfaces), 104)]
    if any(index < 0 or index >= count for index in indexes):
        raise ValueError("Surface references an invalid material slot")
    if any(b"\0" not in materials[offset:offset + 64]
           for offset in range(0, len(materials), 72)):
        raise ValueError("Unterminated BSP material name")
    output.parent.mkdir(parents=True, exist_ok=True)
    with output.open("wb") as stream:
        stream.write(b"QIOMAT1\0" + struct.pack("<II", count, len(indexes)))
        stream.write(materials)
        stream.write(struct.pack(f"<{len(indexes)}i", *indexes))
    print(json.dumps({"map": map_name, "materials": count,
                      "surfaces": len(indexes), "used_slots": len(set(indexes)),
                      "output": str(output)}))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--pk3", type=Path, required=True)
    parser.add_argument("--map", required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    extract(args.pk3, args.map, args.output)
