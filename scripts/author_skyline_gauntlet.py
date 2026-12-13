"""Build the original Skyline Gauntlet course and its in-game layout."""

from argparse import ArgumentParser
from collections import Counter
from hashlib import sha256
import json
from math import atan2, degrees, hypot
from pathlib import Path
from struct import pack, unpack_from

from prepare_recomp import hunks

ROOT = Path(__file__).resolve().parents[1]
STEM = "Floating_City_4"
TILE = 64
# Surface IDs in the race program's material table at $901bf8.
BOOST, VOID, PICKUP, DECK, BRIDGE = 12, 19, 20, 21, 27
START = (18, 58)
# The west launch deck leads north into the switchbacks. The outer east
# straight leads into the southern hairpins and a narrow final climb.
TURNS = [
    (18, 30), (34, 30), (34, 43), (47, 43), (47, 24), (76, 24),
    (76, 39), (65, 39), (65, 52), (87, 52), (87, 70), (59, 70),
    (59, 58), (47, 58), (47, 69), (34, 69), (34, 59), (27, 59),
    (27, 73), (18, 73),
]
BRIDGES = [(71, 24, 4), (87, 62, 4), (69, 70, 5), (34, 64, 2)]


def unit(x, z):
    size = hypot(x, z)
    return x / size, z / size


def course_path():
    points = [START]
    for i, (x, z) in enumerate(TURNS):
        before, after = TURNS[i - 1], TURNS[(i + 1) % len(TURNS)]
        a = unit(before[0] - x, before[1] - z)
        b = unit(after[0] - x, after[1] - z)
        cut = 3.5 if i < 15 else 2.7
        p = x + a[0] * cut, z + a[1] * cut
        q = x + b[0] * cut, z + b[1] * cut
        for step in range(13):
            t = step / 12
            s = 1 - t
            points.append((s * s * p[0] + 2 * s * t * x + t * t * q[0],
                           s * s * p[1] + 2 * s * t * z + t * t * q[1]))
    points.append(START)
    return points


def distance_to(point, a, b):
    x, z = point
    dx, dz = b[0] - a[0], b[1] - a[1]
    t = min(1, max(0, ((x - a[0]) * dx + (z - a[1]) * dz) / (dx * dx + dz * dz)))
    return hypot(x - a[0] - dx * t, z - a[1] - dz * t)


def samples(path, spacing):
    distance = 0
    next_sample = 0
    for a, b in zip(path, path[1:]):
        dx, dz = b[0] - a[0], b[1] - a[1]
        length = hypot(dx, dz)
        while next_sample < distance + length:
            t = (next_sample - distance) / length
            yield a[0] + dx * t, a[1] + dz * t, dx / length, dz / length
            next_sample += spacing
        distance += length


def chunks(blob):
    assert blob[:4] == b"FORM" and blob[8:12] == b"XTRK"
    offset = 12
    while offset < len(blob):
        tag, size = unpack_from(">4sI", blob, offset)
        physical = 224 if tag == b"TILE" else size
        offset += 8
        assert offset + physical <= len(blob)
        yield tag, size, blob[offset:offset + physical]
        offset += physical


def counted(records):
    return pack(">H", len(records)) + b"".join(records)


def world(x, z):
    return round(TILE * x), round(TILE * z)


def route_records(path):
    result = []
    for x, z, vx, vz in samples(path, 2.45):
        left = world(x - vz * .58, z + vx * .58)
        right = world(x + vz * .58, z - vx * .58)
        zw, xw = right[0] - left[0], right[1] - left[1]
        # A negative expression is the passed side of this oriented gate.
        assert xw * vx - zw * vz < 0
        result.append(pack(">6hi", *left, *right, zw, xw, left[1] * zw - left[0] * xw))
    return counted(result)


def checkpoints(path):
    gates, respawns, weapon_targets = [], [], []
    points = list(samples(path, 3.4))
    for x, z, vx, vz in points[1:] + points[:1]:
        a, b = world(x, z)
        yaw = round(degrees(atan2(vx, -vz)) * 2) % 720
        reach = 142
        if abs(vx) > abs(vz):
            high = vx > 0
            endpoints = (a, b + reach, a, b - reach) if high else (a, b - reach, a, b + reach)
            facing = -1 if high else 0
        else:
            high = vz > 0
            endpoints = (a - reach, b, a + reach, b) if high else (a + reach, b, a - reach, b)
            facing = 1 if high else 2
        gates.append(pack(">8h", a, b, yaw, *endpoints, facing))
        respawns.append(pack(">hh", *world(x - vx, z - vz)))
        weapon_targets.append(pack(">hh", a, b))
    return counted(gates), counted(respawns), counted(weapon_targets)


def terrain(path):
    # Tile 44 carries the Floating City gradient index. Leave open sky
    # between decks instead of covering the gaps with a solid texture.
    tiles = bytearray([44] * (128 * 96))
    # Surface coordinates are four times finer than the texture grid.
    surface = bytearray([VOID] * (512 * 256))
    road = set()
    pads = {}

    def place(x, z, tile, material):
        assert 0 <= x < 128 and 16 <= z < 80
        tiles[z * 128 + x] = tile
        i = (z - 16) * 4 * 512 + x * 4
        for row in range(4):
            surface[i + row * 512:i + row * 512 + 4] = bytes([material]) * 4

    for z in range(20, 77):
        for x in range(13, 93):
            gap = min(distance_to((x + .5, z + .5), a, b) for a, b in zip(path, path[1:]))
            if gap > (2.38 if z >= 57 and 22 < x < 39 else 3.12):
                continue
            road.add((x, z))
            bridge = any(hypot(x + .5 - bx, z + .5 - bz) < radius for bx, bz, radius in BRIDGES)
            tile = 30 if bridge else 60 + ((x * 13 + z * 7) % 4)
            place(x, z, tile, BRIDGE if bridge else DECK)

    # The edge stencil is independent of driving direction. A side lamp
    # turns each deck edge into a continuous, readable ribbon at speed.
    directions = ((0, -1), (1, 0), (0, 1), (-1, 0))
    for x, z in road:
        mask = sum(1 << i for i, (dx, dz) in enumerate(directions)
                   if (x + dx, z + dz) not in road)
        if mask:
            place(x, z, 64 + mask - 1, DECK)

    # The faster lines alternate side by section. Their run-offs are long
    # enough to brake before the turn, and the narrow final climb has none.
    boosts = [
        (17, 46, 58), (18, 43, 58), (19, 40, 58), (18, 37, 58),
        (52, 23, 20), (55, 24, 20), (60, 23, 20), (64, 24, 20),
        (76, 31, 59), (75, 33, 59), (86, 58, 59), (87, 61, 59),
        (86, 64, 59), (79, 69, 21), (75, 70, 21), (71, 69, 21),
        (67, 70, 21), (18, 65, 58),
    ]
    for x, z, tile in boosts:
        assert (x, z) in road
        place(x, z, tile, BOOST)
        pads[x, z] = "boost"
    for n, (x, z, vx, vz) in enumerate(samples(path, 5.6)):
        if n < 2:
            continue
        for side in ((-1, 1) if n % 4 == 2 else ((n % 2) * 2 - 1,)):
            spot = int(x + vz * side * 1.12), int(z - vx * side * 1.12)
            if spot in road and spot not in pads:
                place(*spot, 40, PICKUP)
                pads[spot] = "pickup"
    for x in range(15, 21):
        if (x, 58) in road:
            place(x, 58, 42 + x % 2, DECK)
    return tiles, surface, road, pads


def deck_bank():
    """Original magenta composite panels and illuminated white edge lamps."""
    bank = bytearray(0x14000)
    for tile in range(20):
        edges = 0 if tile < 4 or tile == 19 else tile - 3
        for z in range(64):
            for x in range(64):
                grain = (x * 29 ^ z * 43 ^ tile * 11 ^ (x * z)) & 31
                ink = 138 + (grain > 18) + (grain > 28)
                if x in (0, 63) or z in (0, 63):
                    ink = 135
                elif min(x, z, 63-x, 63-z) == 1:
                    ink = 141
                if x in (4, 59) and z in (4, 59):
                    ink = 148
                for bit, distance, along in ((1,z,x),(2,63-x,z),(4,63-z,x),(8,x,z)):
                    if not edges & bit or distance >= 10:
                        continue
                    if distance < 2:
                        ink = 132
                    elif distance < 5:
                        ink = 146
                    elif along % 16 in (6, 7, 8, 9) and distance < 8:
                        ink = 157
                    elif distance < 8:
                        ink = 134
                    else:
                        ink = 145
                offset = (tile // 4) * 0x4000 + tile % 4 + z * 256 + x * 4
                bank[offset] = ink
    return bytes(bank)


def layout(road, pads):
    # 160 x 160, plane-major per row. The menu's layout palette is shared.
    flat = bytearray([74] * (160 * 160))
    def mark(x, z, colour):
        x, z = 2*x - 23, 2*z - 15
        assert 0 <= x < 159 and 0 <= z < 159
        i = z * 160 + x
        flat[i:i+2] = flat[i+160:i+162] = bytes([colour]) * 2
    for (x, z) in road:
        mark(x, z, 81)
    for (x, z), kind in pads.items():
        mark(x, z, 246 if kind == "boost" else 79)
    for x in range(15, 21):
        mark(x, 58, 76)
    raw = bytearray()
    for row in range(160):
        for bit in range(8):
            for col in range(0, 160, 8):
                i = row * 160 + col
                raw.append(sum(((flat[i + n] >> bit) & 1) << (7 - n) for n in range(8)))
    return bytes(raw), bytes(flat)


def build(data):
    table_address = 0x901bf8
    base, program = next((base, content) for base, content in hunks(data / "Race.xtrp")
                         if base <= table_address < base + len(content))
    for material, effect in [(BOOST, 1), (VOID, 9), (PICKUP, 3), (DECK, 6), (BRIDGE, 0)]:
        actual, = unpack_from(">H", program, table_address - base + material * 8 + 4)
        if actual != effect:
            raise ValueError(f"Surface material {material} has effect {actual}, expected {effect}")
    path = course_path()
    tiles, surface, road, pads = terrain(path)
    mission = list(chunks((data / "assets/Tracks/Floating_City_3.Trk").read_bytes()))
    banks = bytearray(next(payload for tag, _, payload in mission if tag == b"TILE"))
    banks[3*32:4*32] = b"Skyline_Deck.Chk".ljust(32, b"\0")
    header = bytearray(mission[0][2])
    title = b"SKYLINE GAUNTLET"
    header[0x22:0x4a] = title.ljust(40, b"\0")
    header[0x20:0x22] = pack(">H", 44)
    start_x, start_z = world(18.5, 60)
    start = pack(">IIH", start_x << 17, start_z << 17, 0)
    header[0x14:0x1e] = start
    check, jump, weapon = checkpoints(path)
    # Sightline cameras sit on outlying platforms or in the median.
    cams = counted([pack(">hh", *world(x, z)) for x, z in
                    [(12,58), (25,43), (40,27), (58,29), (81,30), (71,46),
                     (90,57), (79,67), (62,63), (51,74), (40,62), (23,70)]])
    # Props stand on outside deck tiles and leave the racing line clear.
    objects = []
    edges = {cell for cell in road - pads.keys() if any(
        (cell[0]+dx, cell[1]+dz) not in road for dx,dz in ((1,0),(-1,0),(0,1),(0,-1))
    )}
    for x, z in [(15,58), (21,58), (15,36), (21,36), (45,40), (49,39),
                 (69,21), (69,27), (73,34), (79,34), (84,57), (90,57),
                 (83,68), (83,73), (58,66), (62,66), (29,64), (24,68)]:
        edge = min(edges, key=lambda cell: ((cell[0]-x)**2+(cell[1]-z)**2, cell))
        edges.remove(edge)
        objects.append(pack(">8h", 0, *world(edge[0]+.5, edge[1]+.5), 0, 0, 3, 0, 0))
    replacements = {
        b"XHDR": header, b"TRAK": tiles, b"SURF": surface, b"PATH": check,
        b"JUMP": jump, b"WEPN": weapon, b"ROUT": route_records(path),
        b"BNDS": bytes(6), b"OBJS": counted(objects), b"CAMS": cams, b"KART": start * 8,
        b"TILE": banks,
    }
    body = b"XTRK"
    for tag, size, original in mission:
        current = replacements.get(tag, original)
        body += pack(">4sI", tag, len(current) if tag in replacements and tag != b"TILE" else size) + current
    track = b"FORM" + pack(">I", len(body)) + body
    raw, flat = layout(road, pads)
    length = round(sum(hypot(b[0]-a[0], b[1]-a[1]) for a,b in zip(path,path[1:])) * TILE)
    counts = Counter(pads.values())
    print(f"Skyline Gauntlet: {length:,} course units, {len(TURNS)} bends, "
          f"{counts['boost']} boost pads, {counts['pickup']} pickup tiles, {len(check[2:])//16} checkpoints.")
    return {f"assets/Tracks/{STEM}.Trk": track, "assets/Tiles/Skyline_Deck.Chk": deck_bank(),
            f"assets/Layouts/{STEM}.raw": raw,
            f"art/layouts/{STEM}.raw.idx": flat}


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    authored = build(ROOT / "data")
    for member, content in authored.items():
        path = ROOT / "data" / member
        if args.check:
            if path.read_bytes() != content:
                raise ValueError(f"Authored track differs from {member}")
        else:
            path.write_bytes(content)
    receipt = ROOT / "recomp/assets.json"
    bundle = json.loads(receipt.read_bytes())
    for member, content in authored.items():
        name = "data/" + member
        digest = sha256(content).hexdigest()
        if args.check:
            if bundle["files"].get(name) != digest:
                raise ValueError(f"Bundle receipt differs from {name}")
        else:
            bundle["files"][name] = digest
    if not args.check:
        receipt.write_bytes((json.dumps(bundle, indent=2, sort_keys=True) + "\n").encode())


if __name__ == "__main__":
    main()
