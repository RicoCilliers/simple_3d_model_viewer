"""Generate large model files for benchmarking the loaders.

Everything is written with fixed-point formatting and newline-only line
endings, so the files are byte-stable across runs and easy to compare.

    python tools/make_bench_obj.py [output-dir]      # default: test_geometry/

Produces:

    grid_1k_quads.obj     ~32 x 32 quads, v + vt + vn         (0.14 MB)
    grid_100k_quads.obj   ~317 x 317 quads                    (15.7 MB)
    grid_1m_quads.obj     1000 x 1000 quads                   (167.4 MB)
    tris_100k.obj         ~317 x 317 quads as triangles, v only (7.0 MB)
    grid_1m_quads.glb     the same grid as indexed triangles  (48 MB)
    grid_1m_quads.stl     the same as loose triangles         (100 MB)
    grid_1m_quads.ply     the same as a binary PLY without normals (38 MB)
    grid_1m_quads_ascii.ply  the same as text                 (74 MB)

The files are gitignored (see the note in `test_geometry/README.md`);
`tools/make_bench_blend.py` adds a realistic Blender export on top of these.
"""

import json
import math
import os
import struct
import sys


def write_grid(path, cells, with_uv=True, with_normals=True):
    """A wavy grid of quads, the shape Blender's OBJ exporter produces."""
    size = cells + 1
    height = 0.1

    with open(path, 'w', newline='\n') as f:
        f.write('# %d x %d quads, %s%s\n' % (
            cells, cells,
            'vt' if with_uv else 'no vt', ', vn' if with_normals else ', no vn'))

        # positions, row-major
        chunk = []
        for j in range(size):
            y = j / cells - 0.5
            for i in range(size):
                x = i / cells - 0.5
                z = height * math.sin(x * 6.0) * math.cos(y * 6.0)
                chunk.append('v %.6f %.6f %.6f\n' % (x, y, z))
            if len(chunk) > 65536:
                f.write(''.join(chunk))
                chunk = []
        f.write(''.join(chunk))

        if with_uv:
            chunk = []
            for j in range(size):
                v = j / cells
                for i in range(size):
                    chunk.append('vt %.6f %.6f\n' % (i / cells, v))
                if len(chunk) > 65536:
                    f.write(''.join(chunk))
                    chunk = []
            f.write(''.join(chunk))

        if with_normals:
            # normal of the analytic surface z = height*sin(6x)*cos(6y)
            chunk = []
            for j in range(size):
                y = j / cells - 0.5
                for i in range(size):
                    x = i / cells - 0.5
                    dzdx = height * 6.0 * math.cos(x * 6.0) * math.cos(y * 6.0)
                    dzdy = -height * 6.0 * math.sin(x * 6.0) * math.sin(y * 6.0)
                    length = math.sqrt(dzdx * dzdx + dzdy * dzdy + 1.0)
                    chunk.append('vn %.6f %.6f %.6f\n' % (-dzdx / length, -dzdy / length, 1.0 / length))
                if len(chunk) > 65536:
                    f.write(''.join(chunk))
                    chunk = []
            f.write(''.join(chunk))

        # faces, counter-clockwise, four corners each
        chunk = []
        for j in range(cells):
            for i in range(cells):
                a = j * size + i + 1
                b = a + 1
                c = a + size + 1
                d = a + size
                if with_uv and with_normals:
                    chunk.append('f %d/%d/%d %d/%d/%d %d/%d/%d %d/%d/%d\n' % (
                        a, a, a, b, b, b, c, c, c, d, d, d))
                elif with_uv:
                    chunk.append('f %d/%d %d/%d %d/%d %d/%d\n' % (a, a, b, b, c, c, d, d))
                else:
                    chunk.append('f %d %d %d %d\n' % (a, b, c, d))
            if len(chunk) > 65536:
                f.write(''.join(chunk))
                chunk = []
        f.write(''.join(chunk))


def write_triangles(path, cells):
    """Triangles without UVs or normals, so the loader generates the normals."""
    size = cells + 1
    with open(path, 'w', newline='\n') as f:
        f.write('# %d x %d quads as triangles, v only\n' % (cells, cells))
        chunk = []
        for j in range(size):
            y = j / cells - 0.5
            for i in range(size):
                x = i / cells - 0.5
                z = 0.05 * math.sin(x * 9.0) * math.sin(y * 9.0)
                chunk.append('v %.6f %.6f %.6f\n' % (x, y, z))
            if len(chunk) > 65536:
                f.write(''.join(chunk))
                chunk = []
        f.write(''.join(chunk))

        chunk = []
        for j in range(cells):
            for i in range(cells):
                a = j * size + i + 1
                b = a + 1
                c = a + size + 1
                d = a + size
                chunk.append('f %d %d %d\n' % (a, b, c))
                chunk.append('f %d %d %d\n' % (a, c, d))
            if len(chunk) > 65536:
                f.write(''.join(chunk))
                chunk = []
        f.write(''.join(chunk))


def write_scan(path, triangles):
    """Disconnected triangles with no shared corners and no vt/vn.

    This is the shape a photogrammetry scan or a decimated ZBrush mesh has, and
    it is the hard case for the loader: the vertex merge has nothing to merge,
    so every corner is a fresh vertex and the table is probed at its worst.
    """
    with open(path, 'w', newline='\n') as f:
        f.write('# %d disconnected triangles, v only\n' % triangles)
        state = 12345

        def rand():
            nonlocal state
            state = (state * 1103515245 + 12345) & 0x7fffffff
            return state / 0x7fffffff

        chunk = []
        for i in range(triangles):
            for _ in range(3):
                chunk.append('v %.6f %.6f %.6f\n' % (
                    rand() * 2.0 - 1.0, rand() * 2.0 - 1.0, rand() * 2.0 - 1.0))
            first = i * 3 + 1
            chunk.append('f %d %d %d\n' % (first, first + 1, first + 2))
            if len(chunk) > 65536:
                f.write(''.join(chunk))
                chunk = []
        f.write(''.join(chunk))


def write_binary_grid(path, cells):
    """The same number of triangles as write_grid(), as an indexed GLB with
    normals or, with the .stl or .ply extension, as a binary STL or PLY. A name
    ending with _ascii.ply gives a text PLY."""
    side = cells + 1
    points = [struct.pack('<3f', x / cells * 2.0 - 1.0, y / cells * 2.0 - 1.0,
                          0.1 * math.sin(x * 0.05) * math.cos(y * 0.05))
              for y in range(side) for x in range(side)]
    corners = [(y * side + x, y * side + x + 1, y * side + x + side + 1,
                y * side + x + side) for y in range(cells) for x in range(cells)]
    triangles = [t for a, b, c, d in corners for t in ((a, b, c), (a, c, d))]

    with open(path, 'wb') as f:
        if path.endswith('.stl'):
            f.write(b'grid'.ljust(80) + struct.pack('<I', len(triangles)))
            for a, b, c in triangles:
                f.write(bytes(12) + points[a] + points[b] + points[c] + bytes(2))
            return

        if path.endswith('.ply'):
            ascii = path.endswith('_ascii.ply')
            f.write(('ply\nformat %s 1.0\nelement vertex %d\n'
                     'property float x\nproperty float y\nproperty float z\n'
                     'element face %d\nproperty list uchar int vertex_indices\nend_header\n' % (
                         'ascii' if ascii else 'binary_little_endian',
                         len(points), len(triangles))).encode())
            if ascii:
                f.writelines(b'%.6f %.6f %.6f\n' % struct.unpack('<3f', p) for p in points)
                f.writelines(b'3 %d %d %d\n' % t for t in triangles)
            else:
                f.writelines(points)
                f.writelines(struct.pack('<B3i', 3, *t) for t in triangles)
            return

        count = len(points)
        buffers = [b''.join(points), struct.pack('<3f', 0.0, 0.0, 1.0) * count,
                   b''.join(struct.pack('<3I', *t) for t in triangles)]
        sizes = [len(b) for b in buffers]
        header = json.dumps({
            'asset': {'version': '2.0'},
            'scenes': [{'nodes': [0]}],
            'nodes': [{'mesh': 0}],
            'meshes': [{'primitives': [
                {'attributes': {'POSITION': 0, 'NORMAL': 1}, 'indices': 2}]}],
            'accessors': [
                {'bufferView': 0, 'componentType': 5126, 'count': count, 'type': 'VEC3',
                 'min': [-1.0, -1.0, -0.1], 'max': [1.0, 1.0, 0.1]},
                {'bufferView': 1, 'componentType': 5126, 'count': count, 'type': 'VEC3'},
                {'bufferView': 2, 'componentType': 5125, 'count': len(triangles) * 3,
                 'type': 'SCALAR'}],
            'bufferViews': [{'buffer': 0, 'byteOffset': sum(sizes[:i]), 'byteLength': size}
                            for i, size in enumerate(sizes)],
            'buffers': [{'byteLength': sum(sizes)}]}).encode()
        header += b' ' * (-len(header) % 4)
        f.write(struct.pack('<4s4I', b'glTF', 2, 28 + len(header) + sum(sizes),
                            len(header), 0x4E4F534A) + header)
        f.write(struct.pack('<2I', sum(sizes), 0x004E4942))
        f.writelines(buffers)


def main():
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    out_dir = sys.argv[1] if len(sys.argv) > 1 else os.path.join(root, 'test_geometry')
    os.makedirs(out_dir, exist_ok=True)

    jobs = [
        ('grid_1k_quads.obj', lambda p: write_grid(p, 32)),
        ('grid_100k_quads.obj', lambda p: write_grid(p, 317)),
        ('grid_1m_quads.obj', lambda p: write_grid(p, 1000)),
        ('tris_100k.obj', lambda p: write_triangles(p, 317)),
        ('grid_1m_quads.glb', lambda p: write_binary_grid(p, 1000)),
        ('grid_1m_quads.stl', lambda p: write_binary_grid(p, 1000)),
        ('grid_1m_quads.ply', lambda p: write_binary_grid(p, 1000)),
        ('grid_1m_quads_ascii.ply', lambda p: write_binary_grid(p, 1000)),
    ]

    for name, job in jobs:
        path = os.path.join(out_dir, name)
        job(path)
        print('%-22s %8.1f MB' % (name, os.path.getsize(path) / 1e6), flush=True)


if __name__ == '__main__':
    main()
