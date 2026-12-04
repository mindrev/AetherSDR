#!/usr/bin/env python3
"""Pack Natural Earth land polygons into resources/maps/world_land_50m.bin.

The live grayline panadapter background (src/gui/map/GraylineBackground.cpp)
draws the world from this file. Natural Earth is public domain
(https://www.naturalearthdata.com/about/terms-of-use/).

Usage:
    curl -sSLO https://raw.githubusercontent.com/nvkelso/natural-earth-vector/master/geojson/ne_50m_land.geojson
    python3 scripts/maps/pack_ne_land.py ne_50m_land.geojson resources/maps/world_land_50m.bin

Format (little-endian): b"AGL1", u32 ring count, then for each ring a u32
point count followed by (i16 lon*100, i16 lat*100) pairs. Outer rings and
holes are both stored; the renderer fills with the odd-even rule.
"""

import json
import struct
import sys


def main(src: str, dst: str) -> None:
    with open(src, encoding="utf-8") as f:
        data = json.load(f)

    rings = []
    for feature in data["features"]:
        geom = feature["geometry"]
        polygons = geom["coordinates"] if geom["type"] == "MultiPolygon" else [geom["coordinates"]]
        for polygon in polygons:
            for ring in polygon:
                points = []
                last = None
                for lon, lat in ring:
                    q = (max(-18000, min(18000, round(lon * 100))),
                         max(-9000, min(9000, round(lat * 100))))
                    if q != last:
                        points.append(q)
                        last = q
                if len(points) >= 3:
                    rings.append(points)

    out = bytearray(b"AGL1")
    out += struct.pack("<I", len(rings))
    for ring in rings:
        out += struct.pack("<I", len(ring))
        for lon, lat in ring:
            out += struct.pack("<hh", lon, lat)

    with open(dst, "wb") as f:
        f.write(out)
    print(f"{len(rings)} rings, {sum(map(len, rings))} points, {len(out)} bytes -> {dst}")


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    main(sys.argv[1], sys.argv[2])
