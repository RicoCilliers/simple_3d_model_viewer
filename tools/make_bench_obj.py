"""Generate large Wavefront OBJ files for benchmarking ObjLoader.

Everything is written with fixed-point formatting and newline-only line
endings, so the files are byte-stable across runs and easy to compare.

    python tools/make_bench_obj.py [output-dir]      # default: test_geometry/

Produces:

    grid_1k_quads.obj     ~32 x 32 quads, v + vt + vn         (0.14 MB)
    grid_100k_quads.obj   ~317 x 317 quads                    (15.7 MB)
    grid_1m_quads.obj     1000 x 1000 quads                   (167.4 MB)
    tris_100k.obj         ~317 x 317 quads as triangles, v only (7.0 MB)

The files are gitignored (see the note in `test_geometry/README.md`);
`tools/make_bench_blend.py` adds a realistic Blender export on top of these.
"""

import math
import os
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


def main():
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    out_dir = sys.argv[1] if len(sys.argv) > 1 else os.path.join(root, 'test_geometry')
    os.makedirs(out_dir, exist_ok=True)

    jobs = [
        ('grid_1k_quads.obj', lambda p: write_grid(p, 32)),
        ('grid_100k_quads.obj', lambda p: write_grid(p, 317)),
        ('grid_1m_quads.obj', lambda p: write_grid(p, 1000)),
        ('tris_100k.obj', lambda p: write_triangles(p, 317)),
    ]

    for name, job in jobs:
        path = os.path.join(out_dir, name)
        job(path)
        print('%-22s %8.1f MB' % (name, os.path.getsize(path) / 1e6), flush=True)


if __name__ == '__main__':
    main()
