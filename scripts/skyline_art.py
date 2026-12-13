"""Original indexed road artwork and scenery for Skyline 1."""

from math import cos, pi, sin
from struct import pack

COURSE_TITLE = "Skyline 1"
TILE = 64
VOID_TILE = 40
PICKUP_TILE = 41
JUMP_ENTRY = 75
EAST_GRID = 76
JUMP_DECK, JUMP_LIP, JUMP_LANDING, ROLLER_TILE = 97, 98, 99, 163
GRATE, BRACED_GRATE = 164, 165
DIRECTIONS = ((0, -1), (1, 0), (0, 1), (-1, 0))
EDGE_BANKS = (60, 80, 80, 128, 148)

# The course uses five shades of the same composite panels. Cyan marks
# the racing edge, amber marks braking or service decks, and white marks the grid.
NAVY, SHADE, STEEL, SEAM, SILVER = range(128, 133)
TURQUOISE, LIGHT, IVORY, AMBER, ORANGE, COPPER = range(133, 139)
VIOLET, LILAC, PLUM, BLUE, GLASS, WINDOW = range(139, 145)
MIDNIGHT, DISTANT, ROOF, SLATE, CHARCOAL, SAND = range(145, 151)
RUNWAY, SWITCHYARD, CAUSEWAY, FREIGHT, RETURN, RAIL_RED, RAIL_DARK, RAIL_LIGHT, BOLT = range(151, 160)
PALETTE = [
    0x35445C, 0x3D4D63, 0x4C5B6C, 0x637D91, 0x9CB4C0,
    0x22B8C5, 0x94F9E9, 0xF6F7E9, 0xFFD48C, 0xFF9A50, 0x985A3A,
    0x5F4F6C, 0xD991C2, 0x463649, 0x346071, 0x477689, 0x8CBBC6,
    0x22273E, 0x594B67, 0x8B7186, 0x3F5366, 0x35404A, 0xDBB78F,
    0x3C4879, 0x266976, 0x343E83, 0x645349, 0x61416C,
    0xEC654F, 0x303B54, 0xB5C9DD, 0xE9AD70,
]

# The sign alphabet is drawn for the small roadside displays.
GLYPHS = {
    "0": "75557", "1": "26227", "2": "71747", "5": "74717",
    "A": "25755", "E": "74647", "G": "74557", "I": "72227", "J": "11157",
    "K": "55655", "L": "44447", "N": "57775", "O": "75557",
    "M": "57755", "P": "75644", "S": "74717", "T": "72222", "U": "55557",
    "W": "55577", "Y": "55222",
}


class Pixels:
    def __init__(self, width, height, background=0):
        self.width, self.height = width, height
        self.data = bytearray([background]) * (width * height)

    def rect(self, x0, y0, x1, y1, ink):
        assert 0 <= x0 <= x1 <= self.width and 0 <= y0 <= y1 <= self.height
        paint = bytes([ink]) * (x1 - x0)
        for y in range(y0, y1):
            offset = y * self.width
            self.data[offset + x0:offset + x1] = paint

    def line(self, x, y, x1, y1, ink):
        width, height = abs(x1 - x), abs(y1 - y)
        steps = max(width, height, 1)
        for step in range(steps + 1):
            col = round(x + (x1 - x) * step / steps)
            row = round(y + (y1 - y) * step / steps)
            self.data[row * self.width + col] = ink

    def label(self, caption, x, y, colour, scale=1):
        for letter in caption:
            if letter != " ":
                for row, bits in enumerate(GLYPHS[letter]):
                    for col in range(3):
                        if int(bits) & (4 >> col):
                            left, top = x + col * scale, y + row * scale
                            self.rect(left, top, left + scale, top + scale, colour)
            x += 4 * scale


def panel(ink, darker, highlights, detail=0):
    pic = Pixels(TILE, TILE, ink)
    for z in range(64):
        for x in range(64):
            grain = (x * 29 ^ z * 43 ^ x * z) & 63
            if grain < 4:
                pic.data[z * 64 + x] = highlights
            elif grain > 57:
                pic.data[z * 64 + x] = darker
    pic.rect(0, 0, 64, 1, darker)
    pic.rect(0, 0, 1, 64, darker)
    for x, z in ((4, 4), (58, 4), (4, 58), (58, 58)):
        pic.rect(x, z, x + 2, z + 2, highlights)
    if detail:
        pic.rect(5, 9, 7, 55, highlights)
        pic.rect(57, 9, 59, 55, highlights)
    return pic


def texture(tile):
    bases = (RUNWAY, SWITCHYARD, CAUSEWAY, FREIGHT, RETURN)
    if tile < len(bases):
        return pavement(bases[tile])
    for bank, base, stripe in ((60, RUNWAY, IVORY), (80, SWITCHYARD, LIGHT),
                               (128, FREIGHT, AMBER), (148, RETURN, LILAC)):
        if bank <= tile < bank + 15:
            return edge_line(base, stripe, tile - bank + 1)
    if tile == 95 or tile == 96:
        return rotate(bridge_panel(tile == 96), 1)
    if tile in (JUMP_ENTRY, JUMP_DECK, JUMP_LIP, JUMP_LANDING, ROLLER_TILE):
        return launch_panel(tile)
    if EAST_GRID <= tile < EAST_GRID + 3:
        return rotate(texture(9 + tile - EAST_GRID), 1)
    if tile in (GRATE, BRACED_GRATE):
        return grating(tile == BRACED_GRATE)
    pic = pavement(NAVY)
    if tile in (5, 6, 7, 8):
        # Broken guide line at the fastest approaches. Directions rotate it
        # through the clock positions needed by the road projection.
        for z in (5, 40):
            pic.rect(31, z, 34, z + 19, SILVER)
        return rotate(pic, tile - 5)
    if tile == 9:
        pic.rect(0, 23, 64, 45, CHARCOAL)
        for n in range(8):
            for row in range(2):
                if (row + n) % 2:
                    pic.rect(n * 8, 26 + row * 8, n * 8 + 8, 34 + row * 8, IVORY)
        pic.rect(0, 22, 64, 24, TURQUOISE)
        pic.rect(0, 43, 64, 45, TURQUOISE)
    elif tile in (10, 11):
        pic.rect(7, 13, 57, 15, SILVER)
        pic.rect(7, 13, 9, 31, SILVER)
        pic.rect(55, 13, 57, 31, SILVER)
        pic.label(str(tile - 9), 27, 34, IVORY, 3)
    elif 12 <= tile < 16:
        pic.rect(6, 4, 58, 60, MIDNIGHT)
        pic.rect(8, 6, 56, 58, ORANGE)
        pic.rect(10, 8, 54, 56, COPPER)
        pic.rect(13, 9, 51, 55, RAIL_DARK)
        for z0 in (26, 44):
            for n, colour in enumerate((BOLT, ORANGE, AMBER, IVORY, AMBER, ORANGE, COPPER)):
                pic.line(15, z0+n, 32, z0+n-14, colour)
                pic.line(32, z0+n-14, 49, z0+n, colour)
        return rotate(pic, tile - 12)
    elif 16 <= tile < 20:
        for row in (14, 26, 42):
            pic.rect(4, row, 60, row + 2, AMBER)
        return rotate(pic, tile - 16)
    elif 20 <= tile < 36:
        return shoulder(tile - 20)
    elif 36 <= tile < 40:
        return service_deck(tile - 36)
    elif tile == VOID_TILE:
        return Pixels(TILE, TILE, 32)
    elif tile == PICKUP_TILE:
        pic.rect(9, 8, 55, 56, MIDNIGHT)
        pic.rect(12, 11, 52, 53, TURQUOISE)
        pic.rect(15, 14, 49, 50, BLUE)
        pic.rect(18, 17, 46, 47, NAVY)
        pic.label("P", 25, 20, IVORY, 5)
    elif 42 <= tile < 58:
        turn = (tile - 42) % 4
        number = (tile - 42) // 4
        pic.rect(0, 10, 64, 51, CHARCOAL)
        pic.rect(0, 10, 64, 12, AMBER)
        pic.rect(0, 49, 64, 51, AMBER)
        if number < 3:
            pic.label(("150", "100", "50")[number], (8, 8, 17)[number], 20, IVORY, 4)
        else:
            pic.label("SLOW", 9, 22, AMBER, 3)
        return rotate(pic, turn)
    return pic


def rotate(pic, quarters):
    for _ in range(quarters):
        turned = Pixels(TILE, TILE)
        for z in range(TILE):
            for x in range(TILE):
                turned.data[z * TILE + x] = pic.data[(TILE - 1 - x) * TILE + z]
        pic = turned
    return pic


def pavement(base):
    fine = {NAVY: SHADE, RUNWAY: SHADE, SWITCHYARD: GLASS,
            CAUSEWAY: SEAM, FREIGHT: COPPER, RETURN: PLUM}
    pic = panel(base, RAIL_DARK, fine[base])
    pic.rect(0, 0, 64, 1, RAIL_DARK)
    pic.rect(0, 0, 1, 64, RAIL_DARK)
    return pic


def edge_line(base, stripe, mask):
    pic = pavement(base)
    chamfer = {3: (0, 3, 60, 63), 6: (60, 0, 0, 60),
               9: (3, 63, 63, 3), 12: (3, 0, 63, 60)}.get(mask)
    if chamfer:
        x, z, end_x, end_z = chamfer
        for shift in (-1, 0, 1):
            if x in (0, 63):
                pic.line(x, z+shift, end_x+shift, end_z, stripe)
            else:
                pic.line(x+shift, z, end_x, end_z+shift, stripe)
        return pic
    for bit, rect in enumerate(((0, 2, 64, 5), (59, 0, 62, 64),
                                 (0, 59, 64, 62), (2, 0, 5, 64))):
        if mask & (1 << bit):
            pic.rect(*rect, stripe)
    return pic


def bridge_panel(marked):
    pic = panel(CAUSEWAY, NAVY, GLASS)
    for z in (0, 32):
        pic.rect(0, z, 64, z+3, NAVY)
        pic.rect(0, z+3, 64, z+4, GLASS)
    for x in (8, 52):
        pic.rect(x, 7, x+3, 27, SEAM)
        pic.rect(x, 39, x+3, 59, SEAM)
    if marked:
        pic.rect(31, 9, 34, 26, IVORY)
        pic.rect(31, 41, 34, 58, IVORY)
    return pic


def grating(braced):
    pic = Pixels(TILE, TILE, 32)
    for z in range(64):
        for x in range(64):
            weave = min((x + z) % 16, (x - z) % 16)
            if weave < 3:
                pic.data[z*64+x] = (SLATE, RAIL_LIGHT, SEAM)[weave]
    pic.rect(0, 0, 64, 3, SLATE)
    pic.rect(0, 0, 3, 64, SLATE)
    if braced:
        for i in range(4):
            pic.line(0, i, 63-i, 63, STEEL if i < 2 else SEAM)
    return pic


def launch_panel(tile):
    pic = panel(CHARCOAL if tile == ROLLER_TILE else PLUM, MIDNIGHT, SEAM)
    if tile == JUMP_ENTRY:
        pic.rect(4, 6, 60, 58, MIDNIGHT)
        pic.label("JUMP", 9, 32, IVORY, 3)
        for z in range(3):
            pic.line(23, 23+z, 32, 14+z, LILAC)
            pic.line(32, 14+z, 41, 23+z, LILAC)
    elif tile == JUMP_DECK:
        for x in (4, 57):
            pic.rect(x, 5, x+3, 59, LILAC)
    elif tile == JUMP_LANDING:
        for z in (6, 16, 26):
            pic.rect(0, z, 64, z+4, LIGHT)
    elif tile == JUMP_LIP:
        pic.rect(4, 6, 60, 58, MIDNIGHT)
        for x in range(4, 56, 8):
            pic.line(x, 8, x+6, 17, AMBER)
        pic.label("JUMP", 9, 27, IVORY, 3)
        pic.rect(0, 1, 64, 5, ORANGE)
    else:
        for z in range(10, 60, 10):
            pic.rect(2, z, 62, z+5, SEAM)
            pic.rect(8, z+1, 56, z+2, AMBER)
    return rotate(pic, 3)


def shoulder(mask):
    pic = panel(RAIL_DARK, NAVY, SEAM, 1)
    for z in range(TILE):
        for x in range(TILE):
            for bit, edge, along in ((1, z, x), (2, 63-x, z), (4, 63-z, x), (8, x, z)):
                if not mask & bit or edge >= 21:
                    continue
                if edge < 2:
                    ink = IVORY if along % 16 in (6, 7, 8, 9) else TURQUOISE
                elif edge < 5:
                    ink = MIDNIGHT
                elif edge < 8:
                    ink = RAIL_LIGHT
                elif edge < 12:
                    ink = SEAM
                elif edge < 15:
                    ink = SHADE
                elif edge < 19:
                    ink = RAIL_RED if (along // 8) % 2 else MIDNIGHT
                else:
                    ink = SEAM
                pic.data[z * TILE + x] = ink
    return pic


def service_deck(style):
    pic = panel((CHARCOAL, BLUE, COPPER, PLUM)[style], MIDNIGHT, SEAM, 1)
    for z in (5, 52):
        for n in range(0, 56, 14):
            for stroke in range(3):
                pic.line(n + stroke, z, n + stroke + 4, z+7, (SILVER, TURQUOISE, AMBER, LILAC)[style])
    return pic


def banks():
    for first in (0, 20, 40, 60, 80, 128, 148):
        bank = bytearray(0x14000)
        for tile in range(20):
            start = (tile // 4) * 0x4000 + tile % 4
            bank[start:start + 0x4000:4] = texture(first + tile).data
        yield bytes(bank)


def backdrop():
    """A double-width, seamlessly repeated city panorama at dusk."""
    pic = Pixels(360, 30, 32)
    for x in range(360):
        distant = round(22 + 2 * sin(x*pi/30) + 2 * cos(x*pi/20))
        pic.rect(x, distant, x + 1, 30, ROOF)
    for x, width, roof in [(2, 19, 17), (24, 14, 14), (43, 17, 17), (73, 12, 9),
                           (87, 12, 16), (105, 18, 8), (126, 20, 17), (165, 18, 15),
                           (187, 30, 16), (221, 14, 10), (237, 18, 6), (261, 12, 12),
                           (276, 20, 12), (307, 16, 20), (329, 12, 16), (348, 12, 19)]:
        pic.rect(x, roof, x + width, 30, DISTANT)
        pic.rect(x, roof + 1, x + width - 4, 30, MIDNIGHT)
        pic.rect(x + 2, roof - 2, x + width - 4, roof, SLATE)
        for y in range(roof + 3, 28, 3):
            for col in range(x + 2, x + width - 4, 4):
                if (col ^ (y * 3)) % 5:
                    pic.rect(col, y, col + 2, y + 1, WINDOW if y % 2 else SAND)
    for x, roof in ((78, 8), (113, 6), (245, 3), (338, 14)):
        pic.rect(x, roof - 3, x + 1, roof + 4, SLATE)
        pic.rect(x, roof - 3, x + 1, roof - 2, AMBER)
    pic.rect(0, 29, 360, 30, MIDNIGHT)
    return b"".join(pic.data[y*360:(y+1)*360] * 2 for y in range(30))


def sign(name, accent, width=71):
    pic = Pixels(width, 51)
    for x in (7, width - 12):
        pic.rect(x-5, 43, x+11, 51, MIDNIGHT)
        pic.rect(x, 25, x+5, 46, STEEL)
        pic.rect(x+4, 25, x+5, 46, SILVER)
    pic.rect(0, 0, width, 30, MIDNIGHT)
    pic.rect(2, 2, width - 2, 27, SEAM)
    pic.rect(4, 5, width - 4, 23, NAVY)
    pic.rect(5, 6, width - 5, 7, accent)
    pic.label(name, (width - (len(name)*8-2)) // 2, 10, IVORY, 2)
    for x in range(5, width - 4, 9):
        pic.rect(x, 25, x+3, 26, accent)
    return pic


def beacon(lit):
    pic = Pixels(25, 61)
    pic.rect(0, 53, 25, 61, MIDNIGHT)
    pic.rect(3, 49, 22, 58, SEAM)
    pic.rect(6, 47, 19, 52, STEEL)
    pic.rect(8, 6, 17, 49, SLATE)
    pic.rect(9, 7, 12, 49, SILVER)
    for y in range(19, 48, 7):
        pic.rect(8, y, 17, y+2, MIDNIGHT)
    pic.rect(4, 4, 21, 14, BLUE)
    pic.rect(6, 6, 19, 12, LIGHT if lit else TURQUOISE)
    pic.rect(10, 0, 15, 5, SILVER)
    return pic


def relay(frame):
    pic = Pixels(85, 89)
    cx, cy = 41, 34
    for y in range(7, 68):
        for x in range(5, 78):
            radius = ((x-cx) ** 2 + (y-cy) ** 2) ** .5
            if radius < 32:
                light = x+y < 72
                ink = STEEL if light else MIDNIGHT
                if radius < 28:
                    ink = SEAM if light else CHARCOAL
                if radius < 25:
                    ink = TURQUOISE if (x + y + frame*9) % 23 < 9 else BLUE
                if radius < 21:
                    ink = NAVY
                pic.data[y * pic.width + x] = ink
    for x, y in ((11, 30), (38, 7), (68, 30), (38, 59)):
        pic.rect(x, y, x+5, y+5, SILVER)
    for angle in range(3):
        theta = (angle + frame/3) * 2*pi/3
        x, y = round(cx+16*sin(theta)), round(cy+16*cos(theta))
        for offset in range(4):
            pic.line(cx, cy+offset, x, y+offset, TURQUOISE if offset else LIGHT)
    pic.rect(39, 31, 45, 39, IVORY)
    pic.rect(15, 65, 70, 82, SLATE)
    pic.rect(12, 80, 73, 88, MIDNIGHT)
    for x in range(20, 67, 8):
        pic.rect(x, 69, x+2, 76, SEAM)
    return pic


def freight():
    pic = Pixels(120, 105)
    # A stationary loader carries its beam above the cargo stack.
    pic.rect(91, 12, 114, 95, MIDNIGHT)
    pic.rect(94, 15, 110, 99, COPPER)
    for z in range(19, 81, 10):
        pic.line(96, z, 108, z+8, AMBER)
        pic.line(108, z, 96, z+8, ORANGE)
    pic.rect(7, 10, 116, 14, COPPER)
    pic.rect(7, 7, 116, 10, AMBER)
    pic.rect(19, 14, 23, 38, SLATE)
    pic.rect(16, 35, 27, 42, SILVER)
    pic.rect(85, 93, 119, 105, SLATE)
    pic.rect(4, 94, 91, 105, MIDNIGHT)
    for x, y, w, h, colour in ((0, 42, 57, 24, PLUM), (35, 30, 57, 34, COPPER),
                               (11, 19, 52, 24, VIOLET), (37, 9, 52, 23, SLATE)):
        y += 33
        pic.rect(x, y, x+w, y+h, colour)
        pic.rect(x, y, x+w, y+2, SAND)
        pic.rect(x+w-8, y+2, x+w, y+h, CHARCOAL)
        for rib in range(x+3, x+w-9, 6):
            pic.rect(rib, y+4, rib+2, y+h-3, SHADE)
        pic.rect(x+4, y+5, x+19, y+10, MIDNIGHT)
        pic.rect(x+6, y+7, x+12, y+8, AMBER)
    pic.rect(46, 100, 55, 102, TURQUOISE)
    pic.rect(67, 100, 76, 102, TURQUOISE)
    return pic


def terminal():
    pic = Pixels(119, 135)
    pic.rect(8, 128, 118, 135, MIDNIGHT)
    pic.rect(9, 72, 110, 130, STEEL)
    pic.rect(13, 67, 104, 74, SEAM)
    pic.rect(17, 64, 98, 68, SILVER)
    pic.rect(96, 75, 110, 130, NAVY)
    pic.rect(19, 78, 93, 127, MIDNIGHT)
    for y in (81, 99):
        for x in range(21, 91, 12):
            pic.rect(x, y, x+9, y+14, GLASS)
            pic.rect(x+2, y+2, x+3, y+12, WINDOW)
            if (x+y) % 5 < 2:
                pic.rect(x+6, y+7, x+8, y+12, SAND)
    pic.rect(25, 115, 86, 117, LIGHT)
    pic.label("GATE 01", 30, 119, IVORY, 2)
    pic.rect(45, 23, 71, 65, SHADE)
    pic.rect(52, 23, 55, 65, SEAM)
    for z in range(35, 63, 7):
        pic.rect(46, z, 69, z+1, NAVY)
    pic.rect(20, 19, 97, 31, NAVY)
    pic.rect(24, 20, 92, 25, GLASS)
    pic.rect(24, 26, 93, 28, LIGHT)
    for x in range(34, 90, 11):
        pic.rect(x, 20, x+2, 25, MIDNIGHT)
    pic.rect(26, 14, 92, 19, SEAM)
    pic.rect(43, 10, 68, 15, SILVER)
    pic.rect(59, 1, 61, 12, SILVER)
    pic.rect(59, 0, 62, 2, ORANGE)
    return pic


def sprite(*frames, delay=0):
    size = 8 + 8*len(frames)
    header = bytearray(pack(">4H", len(frames), 0, delay, delay))
    body = bytearray()
    for pic in frames:
        header.extend(pack(">HHI", pic.width, pic.height, size + len(body)))
        # The sprite reader draws pixels upwards along each column.
        body.extend(pic.data[y*pic.width+x] for x in range(pic.width)
                    for y in reversed(range(pic.height)))
    return bytes(header + body)


def scenery():
    return {
        "Skyline_Start.obj": sprite(sign(COURSE_TITLE.upper(), LIGHT)),
        "Skyline_Beacon.obj": sprite(beacon(True), beacon(False), delay=9),
        "Skyline_Relay.obj": sprite(*(relay(frame) for frame in range(3)), delay=5),
        "Skyline_Freight.obj": sprite(freight()),
        "Skyline_Brake.obj": sprite(sign("SLOW", AMBER, 49)),
        "Skyline_Terminal.obj": sprite(terminal()),
    }


def ramp(near, far, length):
    colours = bytearray()
    for n in range(256):
        t = min(1.0, n / length)
        rgb = [round((near >> shift & 255) * (1-t) + (far >> shift & 255) * t)
               for shift in (16, 8, 0)]
        colours.extend(bytes([0, *rgb]))
    return bytes(colours)
