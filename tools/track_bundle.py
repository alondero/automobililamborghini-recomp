"""Same-layout Track Lab bundles. Named buffers are resolved by the native loader.

The road generator uses the USA Circuit 1 table capacities. It keeps
stock event/range records and textures, but generates road/collision/route/grid
data from a generated or imported route. No guest pointers are supplied by the package.
"""
import copy
import math
import struct

HEADER = struct.Struct('<8sHHIQIBBHIIQQQ')
BLOCK = struct.Struct('<BBHIIIQQ')
ROM = 0x525201D7279F34E3


def fingerprint(data):
    value = 0xcbf29ce484222325
    for byte in data:
        value = ((value ^ byte) * 0x100000001b3) & 0xffffffffffffffff
    return value


def extract_source(memory, document):
    pointers = document['provenance']['context_pointers']
    context = int(document['provenance']['active_context'], 16)
    segments = int(pointers['segments'], 16)
    collision = int(pointers['unknown_table'], 16)
    vertices = int(pointers['anchors'], 16)
    waypoints = int(pointers['visibility_end_waypoints'], 16)
    row_count = document['visibility']['row_count']
    lists = [(kind, s['index'], int(s['decoded'][field], 16))
             for s in document['segments']
             for kind, field in [(5, 'road_dl'), (6, 'wall_dl'), (7, 'far_scenery_dl')]
             if s['decoded'][field]]
    first_list = min(a for _, _, a in lists)
    spans = [(0, 0, int(pointers['visibility_base'], 16), row_count * 20),
             (1, 0, vertices, (first_list - vertices) // 16 * 16),
             (2, 0, collision, segments - collision),
             (4, 0, segments, row_count * 64), (8, 0, context + 20, 16 * 28)]
    spans.append((9, 0, memory.u32(0x801265B0 + document['target']['circuit'] * 4), 3200))
    # Exact selected Circuit 1 route range chain is 36->37->38->36;
    # pit ranges39/40 extend the same waypoint buffer through index305.
    if document['target']['circuit'] == 0:
        spans.append((3, 0, waypoints, 306 * 16))
    for kind, index, address in lists:
        end = min([collision] + [a for _, _, a in lists if a > address])
        for pc in range(address, end, 8):
            if memory.u32(pc) >> 24 == 0xB8:
                spans.append((kind, index, address, pc + 8 - address))
                break
        else:
            raise ValueError('Unterminated stock display list')
    blocks = []
    for kind, index, address, size in sorted(spans):
        raw = memory.logical_bytes(address, size).hex()
        blocks.append(dict(kind=kind, index=index, address=address,
                           before_hex=raw, after_hex=raw))
    return dict(format='al-track-source', version=1, blocks=blocks)


def compile_bundle(document):
    if document.get('format') != 'al-track-document' or document.get('version') != 2:
        raise ValueError('Expected al-track-document version 2')
    target = document['target']
    if target.get('game_id') != 'lamborghini.us' or target.get('rom_xxh3_64') != f'{ROM:016x}':
        raise ValueError('Unsupported bundle ROM')
    circuit = target['circuit']
    rows = document['visibility']['row_count']
    if type(circuit) is not int or not 0 <= circuit < 6 or type(rows) is not int or not 2 <= rows <= 200:
        raise ValueError('Invalid circuit or row count')
    source = copy.deepcopy(document['track_source'])
    blocks = source['blocks']
    if not isinstance(blocks, list) or not 1 <= len(blocks) <= 608:
        raise ValueError('Invalid block count')
    visibility = document['visibility']['rows']
    if len(visibility) != rows or any(len(row) != 10 for row in visibility):
        raise ValueError('Invalid visibility shape')
    values = [-1 if value is None else value for row in visibility for value in row]
    if any(type(v) is not int or not -1 <= v < rows for v in values):
        raise ValueError('Invalid visibility reference')
    pvs = next(b for b in blocks if b['kind'] == 0)
    pvs['after_hex'] = struct.pack('>' + 'h' * len(values), *values).hex()
    encoded, keys = [], set()
    for block in sorted(blocks, key=lambda b: (b['kind'], b['index'])):
        kind, index = block['kind'], block['index']
        if type(kind) is not int or not 0 <= kind <= 9 or type(index) is not int:
            raise ValueError('Invalid block identity')
        if not (0 <= index < rows if 5 <= kind <= 7 else index == 0) or (kind, index) in keys:
            raise ValueError('Invalid or duplicate block index')
        keys.add((kind, index))
        before, after = bytes.fromhex(block['before_hex']), bytes.fromhex(block['after_hex'])
        if len(before) != len(after) or not before:
            raise ValueError('Track blocks cannot change capacity')
        if len(after) % (8 if 5 <= kind <= 7 else 28 if kind == 8 else 20 if kind == 0 else 16):
            raise ValueError('Unaligned track block')
        # Include unchanged blocks as guards for the coherent source bundle.
        encoded.append(BLOCK.pack(kind, 0, index, len(after), 0, 0,
                                  fingerprint(before), fingerprint(after)) + after)
    payload = b''.join(encoded)
    if len(payload) + HEADER.size > 2 * 1024 * 1024:
        raise ValueError('Bundle exceeds 2 MiB')
    return HEADER.pack(b'ALTRKBD1', 1, 64, 64 + len(payload), ROM, 2,
                       circuit, 10, rows, len(encoded), len(payload), 0, 0, 0) + payload


class BundleMemory:
    """Read the replaced logical blocks to re-extract the displayed mesh."""
    def __init__(self, source):
        self.blocks = [(b['address'], bytes.fromhex(b['after_hex'])) for b in source['blocks']]

    def logical_bytes(self, address, size):
        for base, data in self.blocks:
            if base <= address and address + size <= base + len(data):
                return data[address - base:address - base + size]
        raise ValueError(f'Address outside track bundle: {address:#x}')

    def u32(self, address):
        return int.from_bytes(self.logical_bytes(address, 4), 'big')


def updated_document(document, source, title):
    doc = copy.deepcopy(document)
    doc['version'] = 2
    doc['track_source'] = source
    doc['authoring'] = {'name': title}
    doc['capabilities'] = {'editable': ['visibility', 'track_bundle'],
                           'inspect_only': ['segments', 'anchors', 'waypoints'],
                           'unsupported': ['arbitrary_topology']}
    blocks = {(b['kind'], b['index']): b for b in source['blocks']}
    segments = bytes.fromhex(blocks[4, 0]['after_hex'])
    vertices = bytes.fromhex(blocks[1, 0]['after_hex'])
    for segment in doc['segments']:
        raw = segments[segment['index'] * 64:segment['index'] * 64 + 64]
        segment['raw_be_hex'] = raw.hex()
        dx, dz = struct.unpack_from('>hh', raw, 16)
        anchor = struct.unpack_from('>H', raw, 32)[0]
        x, z = struct.unpack_from('>h2xh', vertices, anchor * 16)
        segment['decoded']['cull_anchor'] = dict(anchor_index=anchor,
            segment_offset_x=dx, segment_offset_z=dz, world_x=x + dx, world_z=z + dz)
    doc['anchors'] = [dict(index=index, raw_be_hex=vertices[index * 16:index * 16 + 16].hex(),
                           decoded=dict(zip(('x', 'z'), struct.unpack_from('>h2xh', vertices, index * 16))))
                      for index in sorted({s['decoded']['cull_anchor']['anchor_index'] for s in doc['segments']})]
    if (3, 0) in blocks:
        raw = bytes.fromhex(blocks[3, 0]['after_hex'])
        for waypoint in doc['waypoints']['records']:
            offset = waypoint['index'] * 16
            waypoint['raw_be_hex'] = raw[offset:offset + 16].hex()
            waypoint['decoded'].update(zip(('plane_a', 'plane_b', 'progress_or_extent', 'unknown_u16', 'unknown_u32'),
                                          struct.unpack_from('>ffhHI', raw, offset)))
    return doc


def turn_arrows(loop):
    """Return (waypoint, event) turn arrows for the 250-point main loop.

    Mirrors turn_arrows in src/lambo_wdc_track.cpp; see docs/wdc-tracks.md.
    """
    spacing, window, bend_curvature, merge_gap = 2, 20, 1 / 250, 10
    signed_degrees, medium_degrees, sharp_degrees, sharp_radius = 35, 64, 120, 26
    lead = 46
    count_points = len(loop)
    along = [0.0]
    for i in range(count_points):
        along.append(along[-1] + math.dist(loop[i], loop[(i + 1) % count_points]))
    length = along[-1]
    half_window = round(window / spacing)
    if not math.isfinite(length):
        return []
    count = int(length / spacing)
    if count <= 2 * half_window:
        return []
    step = length / count
    points = []
    segment = 0
    for k in range(count):
        s = k * step
        while along[segment + 1] < s:
            segment += 1
        span = along[segment + 1] - along[segment]
        t = (s - along[segment]) / span if span > 0 else 0
        a, b = loop[segment], loop[(segment + 1) % count_points]
        points.append((a[0] + t * (b[0] - a[0]), a[1] + t * (b[1] - a[1])))

    def heading(a, b):
        return math.atan2(b[0] - a[0], b[1] - a[1])

    curvature = []
    for i in range(count):
        a, b, c = points[(i + count - half_window) % count], points[i], points[(i + half_window) % count]
        turn = math.remainder(heading(b, c) - heading(a, b), 2 * math.pi)
        curvature.append(turn / ((math.dist(a, b) + math.dist(b, c)) / 2))

    def side(i):
        return 1 if curvature[i] > bend_curvature else -1 if curvature[i] < -bend_curvature else 0

    # Start on a straight so no bend straddles the wrap.
    origin = next((i for i in range(count) if not side(i)), None)
    if origin is None:
        return []
    runs = []
    i = 0
    while i < count:
        s = side((origin + i) % count)
        if not s:
            i += 1
            continue
        begin = i
        while i < count and side((origin + i) % count) == s:
            i += 1
        if runs and runs[-1][0] == s and (begin - runs[-1][2]) * step < merge_gap:
            runs[-1][2] = i
        else:
            runs.append([s, begin, i])

    arrows = []
    for s, begin, end in runs:
        turn = peak = 0.0
        for i in range(begin, end):
            turn += curvature[(origin + i) % count] * step
            peak = max(peak, abs(curvature[(origin + i) % count]))
        degrees = abs(turn) * 180 / math.pi
        if degrees < signed_degrees:
            continue
        severity = (2 if degrees >= sharp_degrees or (degrees >= medium_degrees and peak >= 1 / sharp_radius)
                    else 1 if degrees >= medium_degrees else 0)
        target = ((origin + begin) % count) * step - lead
        waypoint, best = 0, length
        for i in range(count_points):
            gap = abs(math.remainder(along[i] - target, length))
            if gap < best:
                waypoint, best = i, gap
        arrows.append((waypoint, (23 if s > 0 else 20) + severity))
    return arrows


def rewrite_waypoint_events(waypoints):
    """Replace Circuit 1's tunnel lamps and turn arrows in a 306-record table."""
    def event(i):
        return struct.unpack_from('>h', waypoints, i * 16 + 10)[0]

    def set_event(i, value):
        struct.pack_into('>h', waypoints, i * 16 + 10, value)

    def position(i):
        return struct.unpack_from('>ff', waypoints, i * 16)

    # USA 0x80028380 lights cars with Circuit 1's tunnel lamps between
    # waypoints whose event is 3 (entry) and 4 (exit).
    for i in range(306):
        if event(i) in (3, 4) or 20 <= event(i) <= 25:
            set_event(i, 0)
    loop = [position(i) for i in range(250)]
    for target, arrow in turn_arrows(loop):
        # Lap, pit and checkpoint events keep their waypoints.
        for offset in (0, -1, 1, -2, 2):
            waypoint = (target + offset) % 250
            if event(waypoint):
                continue
            set_event(waypoint, arrow)
            # The pit lane runs a few metres beside the main loop.
            nearest, best = None, 20
            for pit in range(250, 306):
                gap = math.dist(position(pit), loop[waypoint])
                if gap < best:
                    nearest, best = pit, gap
            if nearest is not None and not event(nearest):
                set_event(nearest, arrow)
            break


def elevation_edit(document, segment_index, delta, radius=8000):
    if type(segment_index) is not int or not 0 <= segment_index < len(document['segments']):
        raise ValueError('Invalid elevation segment')
    if not isinstance(delta, (int, float)) or not math.isfinite(delta) or not -3000 <= delta <= 3000:
        raise ValueError('Elevation change must be between -3000 and 3000')
    source = copy.deepcopy(document['track_source'])
    blocks = {(b['kind'], b['index']): b for b in source['blocks']}
    vertices = bytearray.fromhex(blocks[1, 0]['after_hex'])
    preview = document['editor_preview']
    selected = next(g for g in preview['groups'] if g['segment'] == segment_index and g['layer'] == 'road')
    if not selected['vertices']:
        raise ValueError('Selected road segment has no vertices to elevate')
    center = [sum(v[axis] for v in selected['vertices']) / len(selected['vertices']) for axis in (0, 2)]
    updates = {}
    for group in preview['groups']:
        for index, (x, _, z) in zip(group['vertex_indices'], group['vertices']):
            weight = max(0.0, 1.0 - math.hypot(x - center[0], z - center[1]) / radius)
            amount = round(delta * weight * weight * (3 - 2 * weight))
            if index in updates and updates[index] != amount:
                raise ValueError('Instanced vertices require different elevations; choose another segment')
            updates[index] = amount
    for index, amount in updates.items():
        height = struct.unpack_from('>h', vertices, index * 16 + 2)[0] + amount
        if not -32768 <= height <= 32767:
            raise ValueError('Elevation exceeds signed vertex range')
        struct.pack_into('>h', vertices, index * 16 + 2, height)
    blocks[1, 0]['after_hex'] = vertices.hex()
    return updated_document(document, source, f'Elevation edit: segment {segment_index}')


def new_oval(document, radius=20000, half_width=1200):
    return _road_bundle(document, radius, half_width, None, 'New oval')


def new_course(document, route, title, half_width=600, *, standalone=False):
    return _road_bundle(document, 0, half_width, route, title, standalone)


def _road_bundle(document, radius, half_width, route, title, standalone=False):
    if document['target']['circuit'] != 0:
        raise ValueError('Generated roads require Circuit 1 table capacities')
    if route is None and (type(radius) is not int or not 12000 <= radius <= 28000 or
                          type(half_width) is not int or not 800 <= half_width <= 2000):
        raise ValueError('Oval radius must be 12000..28000; half-width 800..2000')
    source = copy.deepcopy(document['track_source'])
    blocks = {(b['kind'], b['index']): b for b in source['blocks']}
    # Generate from the original buffers, retaining padding and immutable state.
    for block in source['blocks']:
        block['after_hex'] = block['before_hex']
    collision = bytearray.fromhex(blocks[2, 0]['before_hex'])
    slots = [i for i in range(len(collision) // 16) if any(collision[i * 16:i * 16 + 16])]
    if len(slots) != 904:
        raise ValueError('Unexpected Circuit 1 collision capacity')
    stations = len(slots) // 2
    rows = document['visibility']['row_count']
    vertices = bytearray.fromhex(blocks[1, 0]['before_hex'])
    segments = bytearray.fromhex(blocks[4, 0]['before_hex'])

    def point(fraction, r=radius):
        if route is not None:
            x, _, z = route.sample(fraction, r - radius)
            return round(x), round(z)
        angle = 2 * math.pi * fraction
        return round(r * math.sin(angle)), round(r * math.cos(angle))

    road = route.road_stations(stations, half_width) if route else None
    bounds = [round(i * stations / rows) for i in range(rows + 1)]
    owners = [next(row for row in range(rows) if bounds[row] <= i < bounds[row + 1]) for i in range(stations)]
    packed_rows = bool(route and route.mesh)
    points3d = []
    for i in range(stations):
        for side, r in enumerate((radius - half_width, radius + half_width)):
            if road:
                points3d.append(tuple(map(round, road[i][side])))
            else:
                x, z = point(i / stations, r)
                points3d.append((x, 0, z))
    for row in range(rows):
        ox, oz = route.row_origin(row, rows) if packed_rows else (0, 0)
        for i in range(bounds[row], bounds[row + 1] + 1):
            for side in range(2):
                x, y, z = points3d[2 * (i % stations) + side]
                index = 2 * (i + (row if packed_rows else 0)) + side
                color = (85, 90, 98, 255) if i % 2 else (110, 115, 123, 255)
                struct.pack_into('>hhhHhh4B', vertices, index*16, x-ox, y, z-oz, 0, 0, 0, *color)
    # Up-facing triangles (negative signed area in X/Z): edge neighbors use
    # the same ordered edge pairs consumed by the game's collision query.
    faces = []
    for i in range(stations):
        a, b, c, d = 2 * i, 2 * i + 1, 2 * ((i + 1) % stations), 2 * ((i + 1) % stations) + 1
        faces.extend([(a, b, c), (b, d, c)])
    if route:
        for face in faces:
            a, b, c = [(points3d[k][0], points3d[k][2]) for k in face]
            if (b[0] - a[0]) * (c[1] - a[1]) >= (b[1] - a[1]) * (c[0] - a[0]):
                raise ValueError(f'{title} has a folded road triangle')
    edges = {}
    for ordinal, face in enumerate(faces):
        for edge in range(3):
            edges.setdefault(tuple(sorted((face[edge], face[(edge + 1) % 3]))), []).append((ordinal, edge))
    neighbors = [[-1] * 3 for _ in faces]
    for linked in edges.values():
        if len(linked) == 2:
            (a, ae), (b, be) = linked
            neighbors[a][ae], neighbors[b][be] = slots[b], slots[a]
    for ordinal, face in enumerate(faces):
        row = owners[ordinal // 2]
        if packed_rows:
            v = 2 * ((ordinal // 2) + row)
            face = (v + 1, v + 3, v + 2) if ordinal % 2 else (v, v + 1, v + 2)
        struct.pack_into('>3H3h2h', collision, slots[ordinal] * 16, *face, *neighbors[ordinal], row, 0)
    vertex_base = blocks[1, 0]['address']
    metadata = (stations + rows) * 32
    matrix = (metadata + 8 + rows * 8 + 63) // 64 * 64
    for row in range(rows):
        start, end = bounds[row : row + 2]
        origin = route.row_origin(row, rows) if packed_rows else (0, 0)
        low = tuple(max(-32767, min(32767, v)) for v in origin)
        struct.pack_into('>hh', segments, row * 64 + 16, *low)
        residual = tuple(v - lowpart for v, lowpart in zip(origin, low))
        if packed_rows:
            struct.pack_into('>II', vertices, metadata, 0x57444332, route.map_percent)
            struct.pack_into('>ii', vertices, metadata + 8 + row * 8, *residual)
        anchors = [
            2 * (round(start + (end - start) * i / 15) + (row if packed_rows else 0)) for i in range(16)
        ]
        struct.pack_into('>16H', segments, row * 64 + 32, *anchors)
        count = (end - start + 1) * 2
        commands = [
            (0xE7000000, 0),
            (0xB6000000, 0x000E3000),
            (0xB7000000, 0x00012205),
            (0xBB000000, 0),
            (0xFCFFFFFF, 0xFFFE793C),
            (
                0x04000000 | count << 10 | (count * 16 - 1),
                vertex_base + (start + (row if packed_rows else 0)) * 32,
            ),
        ]
        for i in range(end - start):
            a, b, c, d = i * 4, i * 4 + 2, i * 4 + 4, i * 4 + 6
            commands.append((0xB1000000 | a << 16 | b << 8 | c, b << 16 | d << 8 | c))
        if standalone and any(residual):
            # The optional NRM runs the same contact hooks. Split oversized
            # render translations across legal signed 16.16 matrices.
            ox, oz = residual
            transforms = []
            while ox or oz:
                dx, dz = (max(-32767, min(32767, i)) for i in (ox, oz))
                transforms.append((0x01040040 if not transforms else 0x01000040, vertex_base + matrix))
                values = (1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, dx, 0, dz, 1)
                struct.pack_into('>16h32x', vertices, matrix, *values)
                matrix += 64
                ox, oz = ox - dx, oz - dz
            commands = transforms + commands + [(0xBD000000, 0)]
        # The scene builder relies on material state left by the stock list.
        # Restore its final combine/texture/geometry state for later sky/HUD lists.
        old = bytes.fromhex(blocks[5, row]['before_hex'])
        last_state = {}
        for offset in range(0, len(old), 8):
            w0, w1 = struct.unpack_from('>II', old, offset)
            if w0 >> 24 in (0xBB, 0xFC, 0xB6, 0xB7):
                last_state[w0 >> 24] = (offset, (w0, w1))
        commands.extend(command for _, command in sorted(last_state.values()))
        commands.append((0xB8000000, 0))
        raw = b''.join(struct.pack('>II', *c) for c in commands)
        if len(raw) > len(old):
            raise ValueError(f'Generated segment {row} exceeds stock display-list capacity')
        blocks[5, row]['after_hex'] = (raw + bytes(len(old) - len(raw))).hex()
    for (kind, _), block in blocks.items():
        if kind in (6, 7):
            old = bytes.fromhex(block['before_hex'])
            block['after_hex'] = (struct.pack('>II', 0xB8000000, 0) + bytes(len(old) - 8)).hex()
    waypoints = bytearray.fromhex(blocks[3, 0]['before_hex'])
    for i in range(306):
        position = i if i < 250 else (216 + (i - 250) * 34 / 33 if i <= 283 else 250 + (i - 283) * 18 / 22)
        pit_offset = 0 if i < 250 else 400 * math.sin(math.pi * (i - 250) / 55)
        x, z = point(position / 250, radius - pit_offset)
        struct.pack_into('>ff', waypoints, i * 16, x / 100, z / 100)
    rewrite_waypoint_events(waypoints)
    grid = bytearray.fromhex(blocks[8, 0]['before_hex'])
    length = route.length if route else 2 * math.pi * radius
    for i in range(16):
        if packed_rows:
            x,height,z,heading,ordinal,waypoint = route.grid_position(i,faces,points3d)
            region = 36 if waypoint <= 17 else 37 if waypoint <= 215 else 38
            struct.pack_into('>7i', grid, i*28, x,height,z,heading,slots[ordinal],region,waypoint)
            continue
        reverse = i >= 8
        slot = i % 8
        fraction = (1 / 250 + (slot // 2) * 900 / length) if reverse else (248 / 250 - (slot // 2) * 900 / length)
        x, z = point(fraction, radius + (-350 if slot % 2 else 350))
        heading = round((90 + fraction * 360 + (180 if reverse else 0)) % 360)
        height = 0
        if route:
            ax, _, az = route.sample(fraction - 0.0001)
            bx, _, bz = route.sample(fraction + 0.0001)
            heading = round(math.degrees(math.atan2(bx - ax, bz - az)) + 180 * reverse) % 360
        progress = (fraction % 1) * stations
        station = int(progress)
        if route:
            # Place each wheelbase center on the triangulated surface, including
            # height and the locally tapered width on a tight starting bend.
            along = progress - station
            across = 0.5 + (-350 if slot % 2 else 350) / (2 * half_width)
            if along + across <= 1:
                face = faces[2 * station]
                weights = (1 - across - along, across, along)
            else:
                face = faces[2 * station + 1]
                weights = (1 - along, across + along - 1, 1 - across)
            corners = [points3d[k] for k in face]
            x, height, z = [round(sum(w * v for w, v in zip(weights, axis)))
                            for axis in zip(*corners)]
        seed = None
        for ordinal in (station * 2, station * 2 + 1):
            face = faces[ordinal]
            points = [(points3d[k][0], points3d[k][2]) for k in face]
            signs = [(b[0] - a[0]) * (z - a[1]) - (b[1] - a[1]) * (x - a[0])
                     for a, b in zip(points, points[1:] + points[:1])]
            if all(value >= 0 for value in signs) or all(value <= 0 for value in signs):
                seed = slots[ordinal]
                break
        if seed is None:
            raise ValueError('Generated spawn is outside the road triangles')
        waypoint = round((fraction % 1) * 250) % 250
        region = 36 if waypoint <= 17 else 37 if waypoint <= 215 else 38
        struct.pack_into('>7i', grid, i * 28, x, height, z, heading, seed, region, waypoint)
    for kind, data in [(1, vertices), (2, collision), (3, waypoints), (4, segments), (8, grid)]:
        blocks[kind, 0]['after_hex'] = data.hex()
    if (9, 0) not in blocks:
        raise ValueError('Re-open a game snapshot to include the minimap source')
    # The live dot renderer scales waypoint coordinates by .061; the outline
    # quad maps texture coordinates0..78 over80 units. Both share camera rotation.
    image = bytearray(3200)
    pixel_radius = radius / 100 * 0.061 * 78 / 80
    if route:
        scale = 0.061 * 78 / 8000 * (route.map_percent/100)
        # Only pixels within 1.5 texels of a sample can receive coverage.
        distances = [[2.0] * 80 for _ in range(80)]
        for i in range(stations):
            x, _, z = route.sample(i / stations)
            u, v = 39 + x * scale, 39 - z * scale
            for py in range(max(0, math.ceil(v - 1.5)), min(80, int(v + 1.5) + 1)):
                for px in range(max(0, math.ceil(u - 1.5)), min(80, int(u + 1.5) + 1)):
                    distances[py][px] = min(distances[py][px], math.hypot(px - u, py - v))
    for y in range(80):
        for x in range(80):
            distance = distances[y][x] if route else abs(math.hypot(x - 39, y - 39) - pixel_radius)
            coverage = min(1, max(0, 1.5 - distance))
            nibble = ((round(7 * coverage) << 1) | 1) if coverage > 0 else 0
            offset = y * 80 + x
            image[offset // 2] |= nibble << (4 if offset % 2 == 0 else 0)
    blocks[9, 0]['after_hex'] = image.hex()
    doc = updated_document(document, source, title)
    doc['authoring']['half_width'] = half_width
    if route is None:
        doc['authoring']['radius'] = radius
    doc['visibility']['rows'] = [[(row + step) % rows for step in (1, 2, 3, 4, -1, -2, -3, -4)] + [None, None] for row in range(rows)]
    return doc
