#!/usr/bin/env python3
"""Makes map.txt, the outlines under the map of the MeshCore app.

    ./map.py LAT LON [KM [WIDE]]           e.g. ./map.py 47.60 -122.33 30
    ./map.py 50 15 0 2500                  all of Europe, without the fine layer
    ./map.py 50 15 0 2500 FILE.osm.pbf...  Europe, and the fine layer for whole countries
    ./map.py --city NAME LAT LON KM FILE.osm.pbf    cities/NAME.txt: every street for KM around the middle
    ./map.py --test

Two layers go into it: OpenStreetMap for KM around the middle (30 if left out, 50 at most, 0 for none), and Natural
Earth for WIDE km around (500 if left out, 3000 at most). The area of the first goes to overpass-api.de, a public
OpenStreetMap server. Natural Earth comes whole from GitHub.
For more than 50 km, get the files of the countries from https://download.geofabrik.de, and `pip install osmium`.
The public server turns away who asks it for that much.
Copy the file to /mnt/SDCARD/MeshCore/. It shows where you are, so think before you share it.
"""
import gzip
import json
import math
import os
import sys
import time
import urllib.error
import urllib.parse
import urllib.request
from concurrent.futures import ThreadPoolExecutor

OVERPASS = 'https://overpass-api.de/api/interpreter'
EARTH = 'https://raw.githubusercontent.com/nvkelso/natural-earth-vector/v5.1.2/geojson/ne_10m_'
LAYERS = {'coastline': 'W', 'rivers_lake_centerlines': 'W', 'lakes': 'W', 'admin_0_boundary_lines_land': 'B',
          'rivers_europe': 'W', 'lakes_europe': 'W', 'populated_places_simple': 'T'} # the two for Europe add smaller ones
ROADS = ('motorway', 'trunk', 'primary')
CITY_ROADS = ROADS + ('secondary', 'tertiary', 'motorway_link', 'trunk_link', 'primary_link')
STREETS = ('residential', 'unclassified', 'living_street', 'pedestrian')
PLACES = ('city', 'town', 'village', 'suburb', 'quarter', 'neighbourhood')  # a city file has the last three
KM = 111.2     # in a degree of latitude
QUERY = '''[out:json][timeout:90][bbox:{}];
(way[natural=coastline];way[waterway=river];
way[natural=water][water~"^(lake|river|reservoir)$"];rel[natural=water][water~"^(lake|river|reservoir)$"];
way[highway~"^(motorway|trunk|primary)$"];node[place~"^(city|town|village)$"];);out geom;'''


def box(lat, lon, km):
    """South, west, north, east."""
    up, side = km / KM, km / KM / math.cos(math.radians(lat))
    return lat - up, lon - side, lat + up, lon + side


def inside(p, b):
    return b[0] <= p[0] <= b[2] and b[1] <= p[1] <= b[3]


def fetch(url, data=None):
    ask = urllib.request.Request(url, data, {'User-Agent': 'map-extract/1.0', 'Accept-Encoding': 'gzip'})
    for wait in (30, 60, 0):
        try:
            with urllib.request.urlopen(ask, timeout=120) as r:
                raw = r.read()
                got = json.loads(gzip.decompress(raw) if r.headers.get('Content-Encoding') == 'gzip' else raw)
            if 'remark' not in got or not wait:  # with one, the server ran out of time or memory and sent a part
                return got
        except (OSError, EOFError, ValueError) as e:  # 429 and 504: the server is busy
            if not wait or isinstance(e, urllib.error.HTTPError) and e.code not in (429, 502, 503, 504):
                raise
        time.sleep(wait)


def around(b):
    got = fetch(OVERPASS, urllib.parse.urlencode({'data': QUERY.format(','.join(f'{x:.5f}' for x in b))}).encode())
    if 'remark' in got:
        sys.exit('OpenStreetMap: ' + got['remark'])
    return got['elements']


def country(file, roads=ROADS, places=PLACES[:3]):
    """What QUERY asks for, from a file."""
    import osmium
    water, lakes = {'lake', 'river', 'reservoir'}, set()
    for o in osmium.FileProcessor(file, osmium.osm.RELATION).with_filter(osmium.filter.TagFilter(('natural', 'water'))):
        if o.tags.get('water') in water:
            lakes |= {m.ref for m in o.members if m.type == 'w'}
    tags = [('place', v) for v in places] + [('highway', v) for v in roads]
    tags += [('natural', 'coastline'), ('natural', 'water'), ('waterway', 'river')]
    for only in (osmium.filter.TagFilter(*tags), osmium.filter.IdFilter(lakes)):  # the shores of a lake may have no tags
        for o in osmium.FileProcessor(file, osmium.osm.NODE | osmium.osm.WAY).with_locations().with_filter(only):
            if o.is_node():
                if 'place' in o.tags:
                    yield {'type': 'node', 'tags': dict(o.tags), 'lat': o.location.lat, 'lon': o.location.lon}
                continue
            road = o.tags.get('highway') in roads
            wet = o.tags.get('natural') == 'coastline' or o.tags.get('waterway') == 'river' or o.tags.get('water') in water
            if not road and not wet and o.id not in lakes:  # a village can be a way too
                continue
            yield {'type': 'way', 'tags': {'highway': o.tags['highway']} if road else {},
                   'geometry': [{'lat': n.lat, 'lon': n.lon} for n in o.nodes if n.location.valid()]}


def join(lines):
    """Joins lines where the end of one is the start of another, in either direction."""
    ends, out = {}, []
    for i, l in enumerate(lines):
        for p in (l[0], l[-1]):
            ends.setdefault(p, []).append(i)
    used = [False] * len(lines)
    for i, l in enumerate(lines):
        if used[i]:
            continue
        used[i], l = True, list(l)
        for _ in range(2):  # from the end, then from what was the start
            while True:
                more = next((j for j in ends[l[-1]] if not used[j]), None)
                if more is None:
                    break
                used[more] = True
                n = lines[more]
                l += n[1:] if n[0] == l[-1] else n[-2::-1]
            l.reverse()
        out.append(l)
    return out


def simpler(line, metres):
    """Drops the points that are less than `metres` off the line without them (Douglas-Peucker)."""
    side = math.cos(math.radians(line[0][0]))
    p = [(b * KM * 1000 * side, a * KM * 1000) for a, b in line]
    keep, todo = {0, len(p) - 1}, [(0, len(p) - 1)]
    while todo:
        a, b = todo.pop()
        (x1, y1), (x2, y2), far, at = p[a], p[b], metres, None
        dx, dy = x2 - x1, y2 - y1
        long = math.hypot(dx, dy)
        for i in range(a + 1, b):
            x, y = p[i][0] - x1, p[i][1] - y1
            off = abs(dx * y - dy * x) / long if long else math.hypot(x, y)
            if off > far:
                far, at = off, i
        if at is not None:
            keep.add(at)
            todo += [(a, at), (at, b)]
    return [line[i] for i in sorted(keep)]


def size(line):
    lat, lon = [p[0] for p in line], [p[1] for p in line]
    return max(max(lat) - min(lat), (max(lon) - min(lon)) * math.cos(math.radians(lat[0]))) * KM * 1000


def pieces(line, b):
    """The parts of a line that are inside, each with a point beyond the edge."""
    out, part = [], []
    for i, p in enumerate(line):
        if inside(p, b) or any(0 <= j < len(line) and inside(line[j], b) for j in (i - 1, i + 1)):
            part.append(p)
        elif part:
            out.append(part)
            part = []
    return [l for l in out + [part] if len(l) > 1]


def town(kind, p, name):
    return f'{kind} {p[0]:.5f},{p[1]:.5f} {" ".join(name.split())}'


def row(kind, line):
    return kind + ''.join(f' {a:.5f},{b:.5f}' for a, b in line)


def fine(elements, b, metres):
    """The lines, and the towns with the large ones first when sorted."""
    water, road, street, towns = [], [], [], []
    for e in elements:
        tags = e.get('tags', {})
        if e['type'] == 'node':
            name = next((tags[k] for k in ('name:en', 'name:sr-Latn', 'int_name', 'name') if tags.get(k)), '')  # in our letters
            if name.strip():
                people = tags.get('population', '')
                towns.append((PLACES.index(tags['place']), -int(people) if people.isdecimal() else 0,
                              (e['lat'], e['lon']), name))
            continue
        for way in [e] if e['type'] == 'way' else e.get('members', []):
            line = [(round(p['lat'], 5), round(p['lon'], 5)) for p in way.get('geometry') or [] if p]
            if len(line) > 1:
                (water if 'highway' not in tags else street if tags['highway'] in STREETS else road).append(line)
    water, road, street = (list(dict.fromkeys(tuple(l) for l in lines)) for lines in (water, road, street))  # some come twice
    water = [l for l in join(water) if size(l) >= 300]
    lines = [row(k, simpler(part, metres)) for k, all_ in (('w', water), ('r', join(road)), ('s', join(street))) for l in all_ for part in pieces(l, b)]
    return lines, [t for t in towns if inside(t[2], b)]


def coarse(kind, features, b):
    out, towns = [], []
    for f in features:
        g = f['geometry']
        if not g:
            continue
        c = g['coordinates']
        if g['type'] == 'Point':
            p = (c[1], c[0])
            if inside(p, b):
                towns.append((f['properties']['scalerank'], -f['properties']['pop_max'], p, f['properties']['name']))
            continue
        lines = {'LineString': [c], 'MultiLineString': c, 'Polygon': c}.get(g['type']) or [ring for part in c for ring in part]
        for l in lines:
            out += [row(kind, simpler(part, 200)) for part in pieces([(p[1], p[0]) for p in l], b)]
    return out + [town('T', p, name) for _, _, p, name in sorted(towns)]


def covered(rows):
    """The squares of a fifth of a degree that have something fine in them, as boxes."""
    at = {(math.floor(float(a) * 5), math.floor(float(b) * 5)) for l in rows for a, b in (p.split(',') for p in l.split()[1:])}
    return [(a / 5, b / 5, (a + 1) / 5, (b + 1) / 5) for a, b in sorted(at)]


def city(name, lat, lon, km, file):
    lat, lon, km = float(lat), float(lon), float(km)
    assert name.replace('-', '').isalnum() and -85 <= lat <= 85 and -180 <= lon <= 180 and 1 <= km <= 30
    b = box(lat, lon, km)
    lines, towns = fine(country(file, CITY_ROADS + STREETS, PLACES[3:]), b, 8)
    out = ['# © OpenStreetMap contributors, ODbL.', 'a {:.5f},{:.5f} {:.5f},{:.5f}'.format(*b)]
    out += lines + [town('t', p, n) for _, _, p, n in sorted(set(towns))]
    os.makedirs('cities', exist_ok=True)
    with open(f'cities/{name}.txt', 'w', encoding='utf-8') as f:
        f.write('\n'.join(out) + '\n')
    print(f'cities/{name}.txt: {len(lines)} lines, {sum(l.count(",") for l in lines)} points, {len(towns)} places')


def test():
    assert join([[(0, 0), (0, 1)], [(0, 2), (0, 1)], [(5, 5), (6, 6)], [(-1, 0), (0, 0)]]) == \
        [[(-1, 0), (0, 0), (0, 1), (0, 2)], [(5, 5), (6, 6)]]
    assert simpler([(0, 0), (0.00001, 0.5), (0, 1)], 25) == [(0, 0), (0, 1)]
    assert simpler([(0, 0), (0.1, 0.5), (0, 1)], 25) == [(0, 0), (0.1, 0.5), (0, 1)]
    loop = [(0, 0), (0, 1), (1, 1), (0, 0)]
    assert simpler(loop, 25) == loop
    b = (0, 0, 10, 10)
    assert pieces([(-2, 5), (-1, 5), (5, 5), (11, 5), (12, 5), (13, 5), (9, 5)], b) == [[(-1, 5), (5, 5), (11, 5)], [(13, 5), (9, 5)]]
    way = {'type': 'way', 'tags': {'highway': 'primary'}, 'geometry': [{'lat': 1, 'lon': 2}, {'lat': 3, 'lon': 4}]}
    lake = {'type': 'relation', 'tags': {'natural': 'water'}, 'members': [{'type': 'way', 'geometry': way['geometry']}, {'type': 'node'}]}
    place = {'type': 'node', 'lat': 1, 'lon': 2, 'tags': {'place': 'town', 'name': 'A\nb'}}
    assert fine([way, lake, place], b, 25) == (['w 1.00000,2.00000 3.00000,4.00000', 'r 1.00000,2.00000 3.00000,4.00000'], [(1, 0, (1, 2), 'A\nb')])
    street = {**way, 'tags': {'highway': 'residential'}}
    assert fine([street], b, 25) == (['s 1.00000,2.00000 3.00000,4.00000'], [])
    assert town('t', (1, 2), 'A\nb') == 't 1.00000,2.00000 A b'
    assert covered(['r 1.05000,-2.05000 1.10000,-2.10000', 'w 1.20001,2.00001 1.05000,-2.01000']) == [(1, -2.2, 1.2, -2), (1.2, 2, 1.4, 2.2)]
    border = {'geometry': {'type': 'MultiLineString', 'coordinates': [[[2, 1], [4, 3]], [[50, 50], [51, 51]]]}}
    assert coarse('B', [border, {'geometry': None}], b) == ['B 1.00000,2.00000 3.00000,4.00000']
    print('map.py ok')


def main():
    if sys.argv[1:] == ['--test']:
        return test()
    if sys.argv[1:2] == ['--city']:
        try:
            return city(*sys.argv[2:])
        except (TypeError, ValueError, AssertionError):
            sys.exit(__doc__)
    files = [a for a in sys.argv[1:] if a.endswith('.pbf')]
    numbers = [a for a in sys.argv[1:] if a not in files]
    try:
        lat, lon, km, wide = [float(x) for x in numbers] + [30, 500][len(numbers) - 2:]
        assert -85 <= lat <= 85 and -180 <= lon <= 180 and (km == 0 or 1 <= km <= 50) and 50 <= wide <= 3000
    except (ValueError, AssertionError):
        sys.exit(__doc__)
    near, far = box(lat, lon, km), box(lat, lon, wide)
    out = []
    with ThreadPoolExecutor() as pool:
        for (name, kind), got in zip(LAYERS.items(), pool.map(lambda n: fetch(EARTH + n + '.geojson'), LAYERS)):
            out += coarse(kind, got['features'], far)
    rows, towns, areas = [], [], []
    for file in files:
        lines, more = fine(country(file), far, 50)
        rows += lines
        towns += more
        areas += covered(lines)
        print(f'{file}: {len(lines)} lines, {len(more)} towns', flush=True)
    if km:
        lines, more = fine(around(near), near, 25)
        rows += lines
        towns += more
        areas.append(near)
    out += rows + [town('t', p, name) for _, _, p, name in sorted(set(towns))]
    head = '# © OpenStreetMap contributors, ODbL. Coarse layer: Natural Earth, public domain.' if areas else '# Natural Earth, public domain.'
    out = [head] + ['a {:.5f},{:.5f} {:.5f},{:.5f}'.format(*a) for a in sorted(set(areas))] + out
    with open('map.txt', 'w', encoding='utf-8') as f:
        f.write('\n'.join(out) + '\n')
    print(f'map.txt: {len(out)} lines, {sum(l.count(",") for l in out)} points')


if __name__ == '__main__':
    main()
