"""Check printed parts: stl_check.py FILE.stl ... prints each file's size and its separate solids
(a part should be one solid; extra ones are loose pieces that would fall off the print)."""
import sys, struct


def triangles(path):
    data = open(path, 'rb').read()
    if data[:5] == b'solid' and b'facet' in data[:300]:
        vs = []
        for line in data.decode('ascii', 'ignore').splitlines():
            line = line.strip()
            if line.startswith('vertex'):
                vs.append(tuple(round(float(v), 4) for v in line.split()[1:4]))
        return [vs[i:i + 3] for i in range(0, len(vs), 3)]
    n = struct.unpack('<I', data[80:84])[0]
    out = []
    for i in range(n):
        f = struct.unpack('<12f', data[84 + i * 50: 84 + i * 50 + 48])
        out.append([tuple(round(v, 4) for v in f[3 + 3 * k: 6 + 3 * k]) for k in range(3)])
    return out


for path in sys.argv[1:]:
    tris = triangles(path)
    parent = {}
    def find(a):
        while parent.setdefault(a, a) != a:
            parent[a] = parent[parent[a]]; a = parent[a]
        return a
    for t in tris:
        a = find(t[0])
        for v in t[1:]:
            b = find(v)
            if a != b:
                parent[b] = a
    groups = {}
    for t in tris:
        groups.setdefault(find(t[0]), []).append(t)
    pts = [v for t in tris for v in t]
    lo = [min(p[i] for p in pts) for i in range(3)]; hi = [max(p[i] for p in pts) for i in range(3)]
    print('%s: %d triangles, %.1f x %.1f x %.1f mm, %d solid(s)' % (path, len(tris), hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2], len(groups)))
    for g in sorted(groups.values(), key=len)[:-1]:
        gp = [v for t in g for v in t]
        print('   loose: %d triangles around x %.1f y %.1f z %.1f' % (len(g), *[sum(p[i] for p in gp) / len(gp) for i in range(3)]))
