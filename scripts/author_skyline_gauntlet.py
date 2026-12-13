"""Build the original Skyline Gauntlet course and its in-game layout."""

from argparse import ArgumentParser
from bisect import bisect_right
from collections import Counter
from hashlib import sha256
import json
from math import atan2, degrees, hypot
from pathlib import Path
from struct import pack, unpack_from

from prepare_recomp import hunks
from skyline_art import (DIRECTIONS, EDGE_BANKS, JUMP_DECK, JUMP_ENTRY, JUMP_LANDING, JUMP_LIP,
                         PALETTE, PICKUP_TILE, ROLLER_TILE, TILE, VOID_TILE,
                         backdrop, banks, ramp, scenery)

ROOT = Path(__file__).resolve().parents[1]
STEM = "Floating_City_4"
START = (14.5, 56.5)
# Surface IDs and their behaviour in the race program's material table.
SHOULDER, ROLLER, BOOST, JUMP, VOID, PICKUP, DECK = 2, 11, 12, 13, 19, 20, 21

# The controls and end of each cubic are in tile units. A single point
# continues the preceding tangent with a straight. Each sector starts
# where the previous one ends, with matching approach and exit tangents.
SECTORS = (
    ("Launch Terminal", (
        ((14.5, 44.5),),
        ((14.5, 39.806), (18.306, 36), (23, 36)),
        ((31.5, 36),),
        ((35.366, 36), (38.5, 32.866), (38.5, 29)),
    )),
    ("Switchyard", (
        ((38.5, 24.858), (41.858, 21.5), (46, 21.5)),
        ((52, 21.5), (53, 33), (63.5, 33)),
        ((72, 33), (73, 24.5), (81.5, 24.5)),
    )),
    ("Azure Causeway", (
        ((86.5, 24.5), (87.5, 29.5), (92.5, 29.5)),
        ((97, 29.5), (98.5, 24.5), (103, 24.5)),
        ((109.351, 24.5), (114.5, 29.649), (114.5, 36)),
        ((114.5, 42.5),),
        ((114.5, 48.5), (105.5, 47), (105.5, 53.5)),
        ((105.5, 60), (111.5, 57.5), (111.5, 64)),
        ((111.5, 69.799), (106.799, 74.5), (101, 74.5)),
    )),
    ("Freight Loop", (
        ((90, 74.5),),
        ((83, 74.5), (83, 62.5), (77.5, 57)),
        ((74.7, 54.2), (71, 51.5), (66, 51.5)),
        ((60.3, 51.5), (56.5, 56.3), (56.5, 62)),
        ((56.5, 69.25), (53.5, 74.5), (47, 74.5)),
        ((42.5, 74.5), (42.5, 64), (36.5, 64)),
        ((31, 64), (32, 72.5), (25.5, 72.5)),
    )),
    ("Beacon Return", (
        ((19.5, 72.5), (14.5, 72), (14.5, 65.5)),
        (START,),
    )),
)

# Fraction of the sector, racing half-width and platform half-width in tiles.
WIDTHS = (
    ((0, 2.8, 3.35), (.23, 2.65, 3.2), (.47, 2.18, 2.75), (1, 2.0, 2.55)),
    ((0, 2.0, 2.55), (.26, 1.77, 2.43), (.64, 2.0, 2.56), (1, 2.42, 2.9)),
    ((0, 2.42, 2.9), (.10, 1.8, 2.14), (.25, 1.85, 2.28), (.41, 2.2, 2.83),
     (.63, 1.8, 2.5), (.82, 2.25, 2.85), (1, 2.46, 3.0)),
    ((0, 2.46, 3.0), (.18, 2.05, 2.72), (.42, 1.9, 2.62), (.61, 2.18, 2.82),
     (.75, 2.0, 2.88), (.82, 1.9, 2.55), (.91, 2.07, 2.96), (1, 2.2, 2.85)),
    ((0, 2.2, 2.85), (.44, 2.1, 2.75), (.66, 2.57, 3.24), (1, 2.8, 3.35)),
)


def unit(x, z):
    length = hypot(x, z)
    return x / length, z / length


def interpolate(a, b, t):
    return a[0] + (b[0]-a[0])*t, a[1] + (b[1]-a[1])*t


def curve(start, controls):
    if len(controls) == 1:
        yield controls[0]
        return
    a, b, end = controls
    steps = 32
    for step in range(1, steps + 1):
        t = step / steps
        ab = interpolate(interpolate(start, a, t), interpolate(a, b, t), t)
        bc = interpolate(interpolate(a, b, t), interpolate(b, end, t), t)
        yield interpolate(ab, bc, t)


class Course:
    def __init__(self):
        self.path = [START]
        self.distances = [0.0]
        self.sector_starts = [0.0]
        for _, segments in SECTORS:
            for controls in segments:
                for point in curve(self.path[-1], controls):
                    x, z = self.path[-1]
                    self.distances.append(self.distances[-1] + hypot(point[0]-x, point[1]-z))
                    self.path.append(point)
            self.sector_starts.append(self.distances[-1])
        self.length = self.distances[-1]

    def at(self, distance):
        distance %= self.length
        i = bisect_right(self.distances, distance) - 1
        a, b = self.path[i:i+2]
        t = (distance - self.distances[i]) / (self.distances[i+1] - self.distances[i])
        return *interpolate(a, b, t), *unit(b[0]-a[0], b[1]-a[1])

    def sector(self, distance):
        return bisect_right(self.sector_starts, distance) - 1

    def sector_distance(self, sector, fraction):
        a, b = self.sector_starts[sector:sector+2]
        return a + (b-a)*fraction

    def widths(self, distance):
        distance %= self.length
        sector = self.sector(distance)
        start, end = self.sector_starts[sector:sector+2]
        fraction = (distance-start)/(end-start)
        for first, last in zip(WIDTHS[sector], WIDTHS[sector][1:]):
            if fraction <= last[0]:
                t = (fraction-first[0])/(last[0]-first[0])
                return interpolate(first[1:], last[1:], t)
        return WIDTHS[sector][-1][1:]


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
    return round(TILE*x), round(TILE*z)


def yaw(vx, vz):
    return round(degrees(atan2(vx, -vz))*2) % 720


def section_point(course, distance, lateral=0):
    x, z, vx, vz = course.at(distance)
    return x - vz*lateral, z + vx*lateral


def route_records(course):
    targets = []
    distance = 0.0
    while distance < course.length:
        x, z, vx, vz = course.at(distance)
        # Move the steering target down-course of the gate. Drivers start
        # steering for the next corner while still approaching this gate.
        dx, dz = course.at(distance + 2.5)[2:]
        change = abs((yaw(dx, dz) - yaw(vx, vz) + 360) % 720 - 360)
        tight = change >= 28
        lane = course.widths(distance)[0] * .29
        target = distance + (1.1 if tight else 1.4)
        first = world(*section_point(course, target, lane))
        second = world(*section_point(course, target, -lane))
        z_weight = round(vz * 256) or 1
        x_weight = round(-vx * 256)
        ax, az = world(x, z)
        assert x_weight*vx - z_weight*vz < 0
        intercept = az*z_weight - ax*x_weight
        targets.append(pack(">6hi", *first, *second, z_weight, x_weight, intercept))
        distance += 1.7 if tight else 2.85
    return counted(targets)


def checkpoints(course, tiles, surface):
    gates, respawns, weapons = [], [], []
    count = round(course.length / 4.5)
    # The line at the grid is the last gate. The other gates follow at
    # even intervals and span the entire drivable platform.
    for index in range(1, count+1):
        distance = index * course.length / count
        x, z, vx, vz = course.at(distance)
        a, b = world(x, z)
        platform = course.widths(distance)[1]
        span = round(TILE * (platform + .75) / max(abs(vx), abs(vz)))
        split = 83 <= x <= 106 and 23 <= z <= 31
        if split:
            # Both branches cross these gates eastbound, even while the
            # bypass bends south and the shortcut is in midair.
            ends = a, round(33.5*TILE), a, round(18.5*TILE)
            facing = -1
        elif abs(vx) > abs(vz):
            direction = 1 if vx > 0 else -1
            ends = (a, b+direction*span, a, b-direction*span)
            facing = -1 if vx > 0 else 0
        else:
            direction = 1 if vz > 0 else -1
            ends = (a-direction*span, b, a+direction*span, b)
            facing = 1 if vz > 0 else 2
        sx, sz, svx, svz = course.at(distance - 1.35)
        jx, jz = world(sx, sz)
        tile = tiles[(jz // TILE)*128 + jx // TILE]
        material = material_at(surface, jx, jz)
        assert tile != VOID_TILE and material not in (VOID, JUMP, ROLLER), (jx, jz)
        gates.append(pack(">8h", a, b, yaw(svx, svz), *ends, facing))
        respawns.append(pack(">hh", jx, jz))
        weapons.append(pack(">hh", a, b))
    return counted(gates), counted(respawns), counted(weapons)


def track_cells(course):
    # Find the nearest point of the racing line to each tile centre. The
    # local search covers the track platform and keeps remote bays distinct.
    nearest = {}
    count = round(course.length * 5)
    for index in range(count):
        distance = index * course.length / count
        x, z, vx, vz = course.at(distance)
        core, platform = course.widths(distance)
        for row in range(int(z)-4, int(z)+5):
            for col in range(int(x)-4, int(x)+5):
                dx, dz = col+.5-x, row+.5-z
                gap_sq = dx*dx + dz*dz
                cell = col, row
                if gap_sq > platform**2 or (cell in nearest and nearest[cell][0] <= gap_sq):
                    continue
                nearest[cell] = gap_sq, distance, vx, vz, core
    return nearest


# Aprons are clustered at landmarks. The edges of the race deck remain
# lit through these areas, with a distinct texture on the service side.
APRONS = [
    (17, 45, 22, 57, 0),
    (55, 35, 65, 40, 1),
    (75, 28, 84, 33, 1),
    (106, 35, 113, 42, 1),
    (94, 69, 104, 72, 2),
    (61, 54, 73, 61, 2),
    (43, 60, 49, 67, 2),
    (19, 65, 27, 70, 3),
]

# Keep a clear lane on the approach to a turn. The tight bends have
# their boosters on the exit and the launch deck has its own pad.
BOOST_ROWS = (
    (0, .14, (-1.25, .05, 1.25)),
    (1, .39, (.6,)),
    (1, .93, (-1.0, .25)),
    (2, .36, (-1.0, .3)),
    (2, .91, (-1.1, .3)),
    (3, .04, (-1.15, .2, 1.2)),
    (3, .53, (-.95, .4)),
    (4, .60, (-1.3, .3, 1.35)),
)

# Each set leaves at least one normal lane open for a clean racing line.
PICKUP_ROWS = {
    0: (.235, .50, .65, .92),
    1: (.14, .30, .58, .79),
    2: (.115, .218, .48, .72, .85),
    3: (.108, .28, .43, .62, .76, .88),
    4: (.18, .49),
}


def heading_tile(vx, vz):
    return round(yaw(vx, vz)/180) % 4


def pads_on_line(course, rows):
    for sector, fraction, offsets in rows:
        distance = course.sector_distance(sector, fraction)
        direction = heading_tile(*course.at(distance)[2:])
        for lateral in offsets:
            x, z = section_point(course, distance, lateral)
            yield (int(x), int(z)), direction


def terrain(course):
    tiles = bytearray([VOID_TILE] * (128 * 96))
    surface = bytearray([VOID] * (512 * 256))
    track = track_cells(course)
    carriageway = {cell for cell, sample in track.items() if sample[0] < sample[4]**2}
    pads = {}

    def place(x, z, tile, material):
        assert 0 <= x < 128 and 16 <= z < 80, (x, z)
        tiles[z*128 + x] = tile
        i = (z-16)*4*512 + x*4
        for row in range(4):
            surface[i+row*512:i+row*512+4] = bytes([material]) * 4

    for x, z in track:
        gap_sq, distance, vx, vz, _ = track[x, z]
        sector = course.sector(distance)
        if (x, z) not in carriageway:
            mask = sum(1 << i for i, (dx, dz) in enumerate(DIRECTIONS)
                       if (x+dx, z+dz) not in track)
            place(x, z, 20 + mask, SHOULDER)
            continue
        edges = sum(1 << i for i, (dx, dz) in enumerate(DIRECTIONS)
                    if (x+dx, z+dz) not in carriageway)
        if edges:
            place(x, z, EDGE_BANKS[sector] + edges - 1, DECK)
        elif sector == 2 and 84 <= x <= 102 and 23 <= z <= 32:
            place(x, z, 95, DECK)
        elif gap_sq < .27 and max(abs(vx), abs(vz)) > .995 and (x+z) % 2 == 0:
            guide = 5 + (abs(vx) > abs(vz))
            place(x, z, guide, DECK)
        else:
            place(x, z, sector, DECK)

    for x0, z0, x1, z1, style in APRONS:
        for z in range(z0, z1):
            for x in range(x0, x1):
                if (x, z) not in track:
                    place(x, z, 36+style, SHOULDER)

    # The north branch is a straight launch deck with two missing tiles
    # in its span. The south deck stays continuous through the split.
    for x in range(83, 111):
        for z in range(19, 26):
            entry = 83 <= x <= 87 and 21 <= z <= (25 if x <= 85 else 24)
            bridge = 85 <= x <= 102 and 19 <= z <= 21 and x not in (94, 95)
            # Give a fast landing room to carry east before the deck
            # tapers into the right-hand bend.
            merge = 98 <= x <= 110 and max(19, x-85) <= z <= 24
            if entry or bridge or merge:
                tile = JUMP_LANDING if x == 96 else JUMP_DECK
                place(x, z, tile, DECK)
    for z in range(19, 22):
        for x in (88, 90):
            place(x, z, 13, BOOST)
            pads[x, z] = "boost"
        place(93, z, JUMP_LIP, JUMP)
        pads[93, z] = "jump"
    for z in (21, 22):
        place(85, z, JUMP_ENTRY, DECK)

    for z in (73, 75):
        place(97, z, ROLLER_TILE, ROLLER)
        pads[97, z] = "roller"

    for cell, direction in pads_on_line(course, BOOST_ROWS):
        assert cell in carriageway and cell not in pads, cell
        place(*cell, 12 + direction, BOOST)
        pads[cell] = "boost"

    rows = [(sector, fraction, (-1.25, .10, 1.25) if i % 2 else (-.9, .8))
            for sector, fractions in PICKUP_ROWS.items() for i, fraction in enumerate(fractions)]
    for cell, _ in pads_on_line(course, rows):
        assert cell in carriageway and cell not in pads, cell
        place(*cell, PICKUP_TILE, PICKUP)
        pads[cell] = "pickup"

    grid_x, grid_z = map(int, START)
    for offset in range(-3, 4):
        place(grid_x + offset, grid_z, 9, DECK)
    for i, z in enumerate(range(grid_z+2, grid_z+10)):
        place(grid_x - i%2, z, 10 + i%2, DECK)
    # Board pairs and bar markings give a braking reference before the
    # westbound turn into the freight loop and the southbound causeway turn.
    for base_x, base_z, direction in ((114, 34, 2), (96, 74, 3), (14, 49, 0)):
        vx, vz = DIRECTIONS[direction]
        for step in range(3):
            for side in (-1, 1):
                cell = base_x + vx*step*2 - vz*side*2, base_z + vz*step*2 + vx*side*2
                if cell in track and cell not in pads:
                    place(*cell, 42 + 4*step + direction, DECK)
            cell = base_x + vx*step*2, base_z + vz*step*2
            if cell in track and cell not in pads:
                place(*cell, 16 + direction, DECK)
    return tiles, surface, track, pads


def barriers(course):
    records = []
    # Catch missed braking on the outside of the fastest bends. The
    # bridge itself keeps its open sides and its illuminated drop edge.
    for sector, start, end, side in (
        (0, .23, .61, -1), (0, .73, .99, 1),
        (1, .08, .45, -1), (1, .47, .72, 1),
        (2, .28, .49, -1), (2, .5, .67, -1), (2, .69, .81, 1), (2, .84, .99, -1),
        (3, .12, .32, -1), (3, .35, .49, 1), (3, .51, .82, -1),
        (3, .51, .63, 1), (3, .75, .95, 1), (3, .86, .98, -1),
        (4, .03, .62, -1),
    ):
        first = course.sector_distance(sector, start)
        last = course.sector_distance(sector, end)
        steps = max(1, round((last-first)/1.15))
        points = []
        for i in range(steps+1):
            distance = first + (last-first)*i/steps
            position = section_point(course, distance, side * (course.widths(distance)[1] - .35))
            points.append(world(*position))
        for (ax, az), (bx, bz) in zip(points, points[1:]):
            dx, dz = unit(bx-ax, bz-az)
            records.append(pack(">8h", ax, az, bx, bz, yaw(dz*side, -dx*side),
                                max(ax,bx), max(az,bz), 0))
    assert len(records) < 255
    return pack(">3H", len(records), 0, 0) + b"".join(records)


def landmarks(course, tiles):
    # Keep large props in service areas and smaller beacons on the
    # shoulders. The decoration prototypes are scenery-only.
    placements = [
        (1, 17.5, 55.7), (1, 11.5, 55.7),
        (6, 20.25, 49.5), (6, 20.5, 55.25),
        (3, 56.5, 36.5), (3, 63.0, 37.5),
        (6, 79, 30.5), (3, 109.5, 37.5),
        (4, 96.5, 70.5), (4, 102.25, 70.5),
        (4, 64.5, 56.5), (4, 70.5, 58.5), (4, 46, 63),
        (3, 22.5, 67.25),
        (2, 86.5, 19.3), (2, 92.3, 19.3), (2, 97.5, 19.3),
    ]
    for sector, fractions in (
        (0, (.06, .20, .36, .62, .86, .97)),
        (1, (.18, .35, .51, .67, .86)),
        (2, (.08, .2, .32, .43, .5, .56, .65, .75, .86, .96)),
        (3, (.14, .26, .43, .6, .83, .93)),
        (4, (.12, .31, .56, .85)),
    ):
        for i, fraction in enumerate(fractions):
            distance = course.sector_distance(sector, fraction)
            side = -1 if i % 2 else 1
            width = course.widths(distance)[1]
            placements.append((2, *section_point(course, distance, side*(width-.87))))
    for sector, fraction in ((0, .20), (0, .74), (1, .05), (2, .255), (2, .464), (3, .08), (3, .737)):
        distance = course.sector_distance(sector, fraction)
        for side in (-1, 1):
            width = course.widths(distance)[1]
            placements.append((5, *section_point(course, distance, side*(width-.87))))
    records = []
    for kind, x, z in placements:
        assert tiles[int(z)*128+int(x)] != VOID_TILE, (kind, x, z)
        records.append(pack(">8h", 0, *world(x, z), 0, 0, kind, 0, 0))
    return counted(records)


def layout(tiles, surface, track, pads):
    # The picker uses 160 x 160 indices, stored as planes within each row.
    flat = bytearray([74] * (160 * 160))
    scale = 1.28
    for y in range(160):
        for x in range(160):
            u, v = int(x / scale + 1), int((y-40) / scale + 16)
            if not (0 <= u < 128 and 16 <= v < 80):
                continue
            cell = u, v
            tile = tiles[v*128 + u]
            if cell in pads:
                colour = {"boost": 246, "pickup": 79, "jump": 76, "roller": 76}[pads[cell]]
            elif tile == 9:
                colour = 76
            elif cell in track:
                colour = 81 if material_at(surface, u*TILE, v*TILE) == DECK else 80
            elif tile != VOID_TILE:
                colour = 75
            else:
                continue
            flat[y*160 + x] = colour
    raw = bytearray()
    for row in range(160):
        for bit in range(8):
            for col in range(0, 160, 8):
                i = row * 160 + col
                raw.append(sum(((flat[i+n] >> bit) & 1) << (7-n) for n in range(8)))
    return bytes(raw), bytes(flat)


def material_at(surface, x, z):
    return surface[(z // 16 - 64)*512 + x // 16]


def check_surfaces(tiles, surface, pads):
    pad_materials = {"boost": BOOST, "pickup": PICKUP, "jump": JUMP, "roller": ROLLER}
    for z in range(16, 80):
        for x in range(128):
            tile = tiles[z*128+x]
            pad = pads.get((x, z))
            expected = VOID if tile == VOID_TILE else pad_materials.get(pad)
            allowed = (DECK, SHOULDER) if expected is None else (expected,)
            for dz in range(0, TILE, 16):
                for dx in range(0, TILE, 16):
                    if material_at(surface, x*TILE+dx, z*TILE+dz) not in allowed:
                        raise ValueError(f"Tile and surface disagree at {x}, {z}")


def check_materials(data):
    address = 0x901bf8
    base, program = next((base, content) for base, content in hunks(data / "Race.xtrp")
                         if base <= address < base + len(content))
    for material, effect in [(SHOULDER, 0), (ROLLER, 4), (BOOST, 1), (JUMP, 2),
                             (VOID, 9), (PICKUP, 3), (DECK, 6)]:
        actual, = unpack_from(">H", program, address - base + material * 8 + 4)
        if actual != effect:
            raise ValueError(f"Surface material {material} has effect {actual}, expected {effect}")


def build(data):
    check_materials(data)
    course = Course()
    tiles, surface, track, pads = terrain(course)
    check_surfaces(tiles, surface, pads)
    check, jump, weapons = checkpoints(course, tiles, surface)
    objects = landmarks(course, tiles)
    starting_x, starting_z = world(START[0], START[1]+2)
    start = pack(">IIH", starting_x << 17, starting_z << 17, 0)
    cameras = counted([pack(">hh", *world(*section_point(course, n, 4.5)))
                       for n in range(12, int(course.length), 16)])
    raw, flat = layout(tiles, surface, track, pads)

    mission = list(chunks((data / "assets/Tracks/Floating_City_3.Trk").read_bytes()))
    template = {tag: payload for tag, _, payload in mission}
    header = bytearray(template[b"XHDR"])
    header[0x14:0x1e] = start
    header[0x1e:0x22] = pack(">HH", 0, VOID_TILE)
    header[0x22:0x4a] = b"SKYLINE GAUNTLET".ljust(40, b"\0")
    palette = bytearray(template[b"CMAP"])
    for i, rgb in enumerate(PALETTE, 128):
        palette[i*4:i*4+4] = pack(">I", rgb)

    art = {
        "assets/Layouts/" + STEM + ".raw": raw,
        "art/layouts/" + STEM + ".raw.idx": flat,
        "assets/Backgrounds/Skyline_City.bck": backdrop(),
    }
    tile_files = ("Skyline_Deck.Chk", "Skyline_Edges.Chk", "Skyline_Signs.Chk",
                  "Skyline_Runway.Chk", "Skyline_Bridge.Chk", "Skyline_Cargo.Chk",
                  "Skyline_Return.Chk")
    for filename, contents in zip(tile_files, banks()):
        art["assets/Tiles/" + filename] = contents
    models = scenery()
    for filename, contents in models.items():
        art["assets/Objects/" + filename] = contents
    prototypes = bytearray(6 * 36)
    for index in range(len(models)):
        offset = index*36
        prototypes[offset+0x18:offset+0x22] = pack(">HII", 3, index+1, 0)
    replacements = {
        b"XHDR": header, b"TRAK": tiles, b"SURF": surface, b"PATH": check,
        b"JUMP": jump, b"WEPN": weapons, b"ROUT": route_records(course),
        b"BNDS": barriers(course), b"OBJS": objects, b"CAMS": cameras, b"KART": start * 8,
        b"TILE": b"".join(name.encode().ljust(32, b"\0") for name in tile_files).ljust(224, b"\0"),
        b"OBJN": b"".join(name.encode().ljust(32, b"\0") for name in models),
        b"OBJX": bytes(192), b"PROT": prototypes,
        b"BNAM": b"Skyline_City.bck".ljust(32, b"\0"),
        b"CMAP": palette, b"HORZ": ramp(0xF8BCB4, 0x527BA0, 62),
        b"GRND": ramp(0x223354, 0x21667C, 178),
    }
    body = bytearray(b"XTRK")
    for tag, size, original in mission:
        payload = replacements.get(tag, original)
        body.extend(pack(">4sI", tag, size if tag == b"TILE" else len(payload)))
        body.extend(payload)
    art["assets/Tracks/" + STEM + ".Trk"] = b"FORM" + pack(">I", len(body)) + body
    counts = Counter(pads.values())
    print(f"Skyline Gauntlet: {round(course.length*TILE):,} units, {len(SECTORS)} sectors, "
          f"{counts['boost']} boost tiles, {counts['pickup']} pickup tiles, "
          f"{(len(objects)-2)//16} props, {(len(check)-2)//16} checkpoints.")
    return art


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    authored = build(ROOT / "data")
    receipt = ROOT / "recomp/assets.json"
    bundle = json.loads(receipt.read_bytes())
    for member, content in authored.items():
        name = "data/" + member
        path = ROOT / name
        digest = sha256(content).hexdigest()
        if args.check:
            if path.read_bytes() != content or bundle["files"].get(name) != digest:
                raise ValueError(f"Authored track data differs from {member}")
        else:
            path.write_bytes(content)
            bundle["files"][name] = digest
    if not args.check:
        receipt.write_bytes((json.dumps(bundle, indent=2, sort_keys=True) + "\n").encode())


if __name__ == "__main__":
    main()
