"""Build the original Skyline 1 course and its in-game layout."""

from argparse import ArgumentParser
from bisect import bisect_right
from collections import Counter
from hashlib import sha256
import json
from math import atan2, degrees, hypot
from pathlib import Path
from struct import pack, unpack_from

from prepare_recomp import hunks
from skyline_art import (BRACED_GRATE, COURSE_TITLE, DIRECTIONS, EAST_GRID, EDGE_BANKS,
                         GRATE, JUMP_DECK, JUMP_ENTRY, JUMP_LANDING, JUMP_LIP, PALETTE,
                         PICKUP_TILE, ROLLER_TILE, TILE, VOID_TILE, backdrop, banks, ramp, scenery)

ROOT = Path(__file__).resolve().parents[1]
STEM = COURSE_TITLE.replace(" ", "_")
START = (41.5, 23.5)
START_YAW = 180
# Surface IDs and their behaviour in the race program's material table.
SHOULDER, ROLLER, BOOST, JUMP, VOID, PICKUP, DECK = 2, 11, 12, 13, 19, 20, 21
GRATING = 27
GAP = range(64, 66)
JUMP_ROWS = range(69, 72)

# The controls and end of each cubic are in tile units. A single point
# continues the preceding tangent with a straight. Each sector starts
# where the previous one ends, with matching approach and exit tangents.
SECTORS = (
    ("Departure Deck", (
        ((57.0, 23.5),),
        ((61.3, 23.5), (61.8, 21.5), (66.5, 21.5)),
        ((73.0, 21.5), (78.5, 28.0), (78.5, 35.5)),
    )),
    ("Crosswind Bridge", (
        ((78.5, 42), (74.5, 46), (68.5, 47.5)),
        ((64.5, 48.5), (60, 49.5), (56.5, 53)),
    )),
    ("Switchyard", (
        ((54, 55.5), (53.5, 57), (53.5, 59.5)),
        ((53.5, 63.5), (56.5, 65), (60.5, 65)),
        ((66.5, 65), (67.5, 61), (72, 56.5)),
        ((76.5, 52), (81.5, 50.5), (86.5, 50.5)),
        ((91, 50.5), (93.5, 54.5), (93.5, 59)),
    )),
    ("Freight Run", (
        ((93.5, 67), (91, 73), (83.5, 73)),
        ((77.5, 73),),
        ((74.9, 73), (74.7, 76.65), (72, 76.65)),
        ((68.75, 76.65),),
        ((65.25, 76.65), (64.5, 73), (60.5, 73)),
        ((56, 73),),
    )),
    ("Beacon Return", (
        ((51, 73), (49.5, 69), (47, 64)),
        ((44.5, 59), (40, 56.5), (40, 51.5)),
        ((40, 46.5), (45.5, 45.5), (45.5, 41.3)),
        ((45.5, 36), (41.5, 34), (36, 34)),
        ((32, 34), (26, 35), (26, 30)),
        ((26, 25), (31, 23.5), (35, 23.5)),
        (START,),
    )),
)

# Fraction of the sector, racing half-width and platform half-width in tiles.
WIDTHS = (
    ((0, 2.6, 3.1), (.25, 2.55, 3.05), (.60, 2.15, 2.7), (1, 1.95, 2.55)),
    ((0, 1.95, 2.55), (.30, 1.65, 2.13), (.69, 1.68, 2.18), (1, 2.05, 2.65)),
    ((0, 2.05, 2.65), (.24, 2.35, 2.95), (.46, 1.9, 2.48), (.68, 1.7, 2.25),
     (.88, 2.05, 2.8), (.94, 2.12, 3.05), (1, 2.2, 2.8)),
    ((0, 2.2, 2.8), (.18, 2.15, 2.74), (.38, 2.55, 3), (.62, 2.15, 2.8),
     (.77, 1.95, 2.53), (.90, 1.94, 2.51), (1, 2.05, 2.65)),
    ((0, 2.05, 2.65), (.25, 1.82, 2.42), (.52, 2.0, 2.63), (.75, 2.22, 2.86), (1, 2.6, 3.1)),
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
        split = course.sector(distance % course.length) == 3 and 56 <= x <= 78 and vx < 0
        if split:
            # Both branches cross westbound, including the short leap.
            ends = a, round(68.5*TILE), a, round(79.5*TILE)
            facing = 0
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
    (45, 26, 56, 32, 0),
    (66, 24, 74, 32, 0),
    (77, 39, 83, 45, 1),
    (59, 53, 66, 61, 1),
    (79, 46, 89, 49, 2),
    (84, 67, 91, 71, 2),
    (34, 48, 39, 58, 3),
    (30, 26, 36, 31, 3),
]

# Keep a clear lane on the approach to a turn. The tight bends have
# their boosters on the exit and the launch deck has its own pad.
BOOST_ROWS = (
    (0, .13, (-1.25, .05, 1.25)), (0, .27, (-1.15, .85)),
    (1, .36, (.8,)), (1, .59, (-.75,)),
    (2, .365, (-1.0, .12, 1.0)), (2, .65, (-.85, .6)),
    (3, .34, (-1.15, .05, 1.15)),
    (4, .265, (-.85, .5)), (4, .54, (-.85, .5)), (4, .88, (-1.2, .25, 1.2)),
)

# Each set leaves at least one normal lane open for a clean racing line.
PICKUP_ROWS = {
    0: (.205, .40, .73, .92),
    1: (.17, .71, .91),
    2: (.14, .28, .50, .74, .875),
    3: (.135, .47, .78, .92),
    4: (.11, .32, .47, .71, .81),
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
        if sector == 1 and distance < course.sector_distance(1, .88):
            place(x, z, BRACED_GRATE if (x+z) % 3 == 0 else GRATE, GRATING)
        elif edges:
            place(x, z, EDGE_BANKS[sector] + edges - 1, DECK)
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

    # The westbound freight bypass trades a slower dogleg for a gap jump.
    # Flared ends let the two routes share a clear entrance and exit.
    for x in range(52, 80):
        for z in range(69, 76):
            entry = 73 <= x <= 79 and z >= 71
            bridge = 56 <= x <= 78 and z in JUMP_ROWS and x not in GAP
            merge = x <= 60 and max(69, 124-x) <= z <= 74
            if entry or bridge or merge:
                tile = JUMP_LANDING if x == GAP.start-1 else JUMP_DECK
                place(x, z, tile, DECK)
    for z in JUMP_ROWS:
        for x in (69, 72):
            place(x, z, 15, BOOST)
            pads[x, z] = "boost"
        for x in GAP:
            place(x, z, VOID_TILE, VOID)
        place(GAP.stop, z, JUMP_LIP, JUMP)
        pads[GAP.stop, z] = "jump"
    for z in (71, 72):
        place(76, z, JUMP_ENTRY, DECK)
    for x in (63, GAP.stop):
        place(x, JUMP_ROWS.start-1, 37, SHOULDER)

    for z in (22, 24):
        place(55, z, ROLLER_TILE, ROLLER)
        pads[55, z] = "roller"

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
    for offset in range(-2, 3):
        place(grid_x, grid_z + offset, EAST_GRID, DECK)
    for i, x in enumerate(range(grid_x-2, grid_x-10, -1)):
        place(x, grid_z + i%2, EAST_GRID + 1 + i%2, DECK)
    # Board pairs and bar markings give a braking reference before the
    # westbound turn into the freight loop and the southbound causeway turn.
    for base_x, base_z, direction in ((59, 22, 1), (62, 50, 3), (86, 73, 3)):
        vx, vz = DIRECTIONS[direction]
        for step in range(3):
            for side in (-1, 1):
                cell = base_x + vx*step*2 - vz*side*2, base_z + vz*step*2 + vx*side*2
                if cell in track and cell not in pads and tiles[cell[1]*128+cell[0]] != VOID_TILE:
                    place(*cell, 42 + 4*step + direction, DECK)
            cell = base_x + vx*step*2, base_z + vz*step*2
            if cell in track and cell not in pads and tiles[cell[1]*128+cell[0]] != VOID_TILE:
                place(*cell, 16 + direction, DECK)
    return tiles, surface, track, pads


def barriers(course):
    records = []
    # Catch missed braking on the outside of the fastest bends. The
    # bridge itself keeps its open sides and its illuminated drop edge.
    for sector, start, end, side in (
        (0, 0, .99, -1), (0, .02, .65, 1),
        (1, .79, 1, 1),
        (2, 0, .56, 1), (2, .21, .43, -1), (2, .56, 1, -1),
        (3, 0, .99, -1), (3, .02, .40, 1), (3, .665, .725, 1),
        (4, .08, .44, -1), (4, .29, .67, 1), (4, .68, .99, -1),
    ):
        first = course.sector_distance(sector, start)
        last = course.sector_distance(sector, end)
        steps = max(1, round((last-first)/1.42))
        points = []
        for i in range(steps+1):
            distance = first + (last-first)*i/steps
            position = section_point(course, distance, side * (course.widths(distance)[1] - .35))
            points.append(world(*position))
        for (ax, az), (bx, bz) in zip(points, points[1:]):
            if ax == bx and az == bz:
                continue
            dx, dz = unit(bx-ax, bz-az)
            records.append(pack(">8h", ax, az, bx, bz, yaw(dz*side, -dx*side),
                                max(ax,bx), max(az,bz), 0))
    assert len(records) < 255
    return pack(">3H", len(records), 0, 0) + b"".join(records)


def landmarks(course, tiles):
    # Keep large props in service areas and smaller beacons on the
    # shoulders. The decoration prototypes are scenery-only.
    placements = [
        (1, 42.25, 21.1), (1, 42.25, 25.9),
        (6, 48.5, 28.5), (6, 68.5, 27.5),
        (3, 80, 42), (3, 62.5, 56.5),
        (4, 82.5, 47.5), (4, 86.5, 47.5),
        (4, 87, 68), (4, 89.4, 69.8),
        (3, 36.5, 53.3), (6, 33, 28.5),
        (2, 75.25, 69.5), (2, 66.5, 68.5), (2, 63.5, 68.5),
    ]
    for sector, fractions in (
        (0, (.08, .25, .48, .64, .83)),
        (1, (.09, .27, .50, .76, .98)),
        (2, (.08, .25, .40, .60, .78, .93)),
        (3, (.11, .24, .43, .62, .78, .93)),
        (4, (.08, .21, .37, .52, .67, .83, .96)),
    ):
        for i, fraction in enumerate(fractions):
            distance = course.sector_distance(sector, fraction)
            side = -1 if i % 2 else 1
            width = course.widths(distance)[1]
            placements.append((2, *section_point(course, distance, side*(width-.87))))
    for sector, fraction in ((0, .46), (1, .795), (2, .07), (3, .30), (4, .43)):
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
    filled = [(i % 128, i // 128) for i, tile in enumerate(tiles) if tile != VOID_TILE]
    left, right = min(x for x, _ in filled), max(x for x, _ in filled) + 1
    top, bottom = min(z for _, z in filled), max(z for _, z in filled) + 1
    scale = 148 / max(right-left, bottom-top)
    mid_x, mid_z = (left+right)/2, (top+bottom)/2
    for y in range(160):
        for x in range(160):
            u, v = int(mid_x + (x-80) / scale), int(mid_z + (y-80) / scale)
            if not (0 <= u < 128 and 16 <= v < 80):
                continue
            cell = u, v
            tile = tiles[v*128 + u]
            if cell in pads:
                colour = {"boost": 246, "pickup": 79, "jump": 76, "roller": 76}[pads[cell]]
            elif tile == EAST_GRID:
                colour = 76
            elif tile in (JUMP_DECK, JUMP_ENTRY, JUMP_LANDING):
                colour = 80
            elif cell in track:
                colour = 81 if material_at(surface, u*TILE, v*TILE) in (DECK, GRATING) else 80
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
            allowed = (DECK, SHOULDER, GRATING) if expected is None else (expected,)
            for dz in range(0, TILE, 16):
                for dx in range(0, TILE, 16):
                    if material_at(surface, x*TILE+dx, z*TILE+dz) not in allowed:
                        raise ValueError(f"Tile and surface disagree at {x}, {z}")


def check_materials(data):
    address = 0x901bf8
    base, program = next((base, content) for base, content in hunks(data / "Race.xtrp")
                         if base <= address < base + len(content))
    for material, effect in [(SHOULDER, 0), (ROLLER, 4), (BOOST, 1), (JUMP, 2),
                             (VOID, 9), (PICKUP, 3), (DECK, 6), (GRATING, 0)]:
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
    starting_x, starting_z = world(START[0]-2, START[1])
    start = pack(">IIH", starting_x << 17, starting_z << 17, START_YAW)
    cameras = counted([pack(">hh", *world(*section_point(course, n, 4.5)))
                       for n in range(12, int(course.length), 16)])
    raw, flat = layout(tiles, surface, track, pads)

    mission = list(chunks((data / "assets/Tracks/Floating_City_3.Trk").read_bytes()))
    template = {tag: payload for tag, _, payload in mission}
    header = bytearray(template[b"XHDR"])
    header[0x14:0x1e] = start
    header[0x1e:0x22] = pack(">HH", 0, VOID_TILE)
    header[0x22:0x4a] = COURSE_TITLE.upper().encode("ascii").ljust(40, b"\0")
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
    print(f"{COURSE_TITLE}: {round(course.length*TILE):,} units, {len(SECTORS)} sectors, "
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
