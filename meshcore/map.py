#!/usr/bin/env python3
"""Makes map.txt, the outlines under the map of the MeshCore app.

    ./map.py LAT LON [KM [WIDE]]     e.g. ./map.py 47.60 -122.33 30
    ./map.py 50 15 0 2500            all of Europe, without the fine layer
    ./map.py --test

Two layers go into it: OpenStreetMap for KM around the middle (30 if left out, 50 at most, 0 for none), and Natural
Earth for WIDE km around (500 if left out, 3000 at most). The area of the first goes to overpass-api.de, a public OpenStreetMap server. Natural Earth comes whole from GitHub.
Copy the file to /mnt/SDCARD/MeshCore/. It shows where you are, so think before you share it.
"""
import json
import math
import sys
import urllib.parse
import urllib.request
from concurrent.futures import ThreadPoolExecutor

OVERPASS = 'https://overpass-api.de/api/interpreter'
EARTH = 'https://raw.githubusercontent.com/nvkelso/natural-earth-vector/v5.1.2/geojson/ne_10m_'
LAYERS = {'coastline': 'W', 'rivers_lake_centerlines': 'W', 'lakes': 'W', 'admin_0_boundary_lines_land': 'B',
          'rivers_europe': 'W', 'lakes_europe': 'W', 'populated_places_simple': 'T'} # the two for Europe add smaller ones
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
    ask = urllib.request.Request(url, data, {'User-Agent': 'map-extract/1.0'})
    with urllib.request.urlopen(ask, timeout=120) as r:
        return json.load(r)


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


def fine(elements, b):
    water, road, towns = [], [], []
    for e in elements:
        tags = e.get('tags', {})
        if e['type'] == 'node':
            if tags.get('name'):
                people = tags.get('population', '')
                towns.append((('city', 'town', 'village').index(tags['place']), -int(people) if people.isdecimal() else 0,
                              (e['lat'], e['lon']), tags['name']))
            continue
        for way in [e] if e['type'] == 'way' else e.get('members', []):
            line = [(round(p['lat'], 5), round(p['lon'], 5)) for p in way.get('geometry') or [] if p]
            if len(line) > 1:
                (road if 'highway' in tags else water).append(line)
    water = [l for l in join(water) if size(l) >= 300]
    lines = [row(k, simpler(part, 25)) for k, all_ in (('w', water), ('r', join(road))) for l in all_ for part in pieces(l, b)]
    return lines + [town('t', p, name) for _, _, p, name in sorted(towns) if inside(p, b)]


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
    assert fine([way, lake, place], b) == ['w 1.00000,2.00000 3.00000,4.00000', 'r 1.00000,2.00000 3.00000,4.00000', 't 1.00000,2.00000 A b']
    border = {'geometry': {'type': 'MultiLineString', 'coordinates': [[[2, 1], [4, 3]], [[50, 50], [51, 51]]]}}
    assert coarse('B', [border, {'geometry': None}], b) == ['B 1.00000,2.00000 3.00000,4.00000']
    print('map.py ok')


def main():
    if sys.argv[1:] == ['--test']:
        return test()
    try:
        lat, lon = float(sys.argv[1]), float(sys.argv[2])
        km = float(sys.argv[3]) if len(sys.argv) > 3 else 30
        wide = float(sys.argv[4]) if len(sys.argv) > 4 else 500
        assert -85 <= lat <= 85 and -180 <= lon <= 180 and (km == 0 or 1 <= km <= 50) and 50 <= wide <= 3000
    except (IndexError, ValueError, AssertionError):
        sys.exit(__doc__)
    near, far = box(lat, lon, km), box(lat, lon, wide)
    out = ['# Natural Earth, public domain.']
    if km:
        out = ['# © OpenStreetMap contributors, ODbL. Coarse layer: Natural Earth, public domain.',
               'a {:.5f},{:.5f} {:.5f},{:.5f}'.format(*near)]
    with ThreadPoolExecutor() as pool:
        area = ','.join(f'{x:.5f}' for x in near)
        detail = pool.submit(fetch, OVERPASS, urllib.parse.urlencode({'data': QUERY.format(area)}).encode()) if km else None
        for (name, kind), got in zip(LAYERS.items(), pool.map(lambda n: fetch(EARTH + n + '.geojson'), LAYERS)):
            out += coarse(kind, got['features'], far)
        got = detail.result() if detail else {'elements': []}
    if 'remark' in got:  # it ran out of time or memory, and answers with a part
        sys.exit('OpenStreetMap: ' + got['remark'])
    out += fine(got['elements'], near)
    with open('map.txt', 'w', encoding='utf-8') as f:
        f.write('\n'.join(out) + '\n')
    print(f'map.txt: {len(out)} lines, {sum(l.count(",") for l in out)} points')


if __name__ == '__main__':
    main()
