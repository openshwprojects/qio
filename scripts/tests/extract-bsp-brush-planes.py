"""Extract Q3 world-brush planes for the Bullet regression/benchmark fixture.

Only parses the BSP's structural records. The C++ test uses production Bullet
plane-to-vertex conversion and QIO's content filter, plane sign and unit scale.
No copyrighted map data is added to the repository.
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
    records = {}
    for index, name, size in ((1, "materials", 72), (2, "planes", 16),
                              (7, "models", 40), (8, "brushes", 12), (9, "sides", 8)):
        offset, length = struct.unpack_from("<II", data, 8 + index * 8)
        if offset + length > len(data) or length % size:
            raise ValueError(f"Invalid {name} lump")
        records[name] = [data[i:i + size] for i in range(offset, offset + length, size)]
    first_brush, num_brushes = struct.unpack_from("<II", records["models"][0], 32)
    selected = []
    for brush_num in range(first_brush, first_brush + num_brushes):
        first_side, num_sides, material = struct.unpack("<III", records["brushes"][brush_num])
        contents, = struct.unpack_from("<I", records["materials"][material], 68)
        if not contents & (1 | 0x10000):
            continue
        planes = []
        for side in range(first_side, first_side + num_sides):
            plane_index, = struct.unpack_from("<I", records["sides"][side])
            planes.append(records["planes"][plane_index])
        selected.append((brush_num, planes))
    output.parent.mkdir(parents=True, exist_ok=True)
    with output.open("wb") as stream:
        stream.write(b"QIOPLN1\0" + struct.pack("<I", len(selected)))
        for brush_num, planes in selected:
            stream.write(struct.pack("<II", brush_num, len(planes)))
            stream.write(b"".join(planes))
    print(json.dumps({"map": map_name, "bsp_version": version, "world_brushes": num_brushes,
                      "solid_world_brushes": len(selected), "output": str(output)}))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--pk3", type=Path, required=True)
    parser.add_argument("--map", required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    extract(args.pk3, args.map, args.output)
