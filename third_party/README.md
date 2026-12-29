# Vendored third-party code

Code that is compiled into the executable rather than taken from vcpkg, so a
deployed copy needs no extra DLLs. Each entry below records the exact pin, the
files taken, the licence and how to update it.

| Library | Version (pin) | Licence | Used for |
| --- | --- | --- | --- |
| [ufbx](https://github.com/ufbx/ufbx) | 0.23.1 | MIT or Unlicense | FBX reading |
| [fast_float](https://github.com/fastfloat/fast_float) | 5.0.0 | MIT | string-to-float conversion |
| [cgltf](https://github.com/jkuhlmann/cgltf) | 1.15 + 85cd623 | MIT | glTF parsing |
| [meshoptimizer](https://github.com/zeux/meshoptimizer) | 1.3 | MIT | decompressing glTF buffers |

Ground rule for anything added here: permissive licence only (MIT, BSD, zlib,
Apache-2.0, public domain), the licence file kept next to the code, and the pin
recorded above. Blender is GPL-2.0-or-later -- it is a source of ideas for this
project (the OBJ loader pointer scanning, deferred repair and the fast_float
choice all came from reading its importer), never a source of code.

## ufbx

* **Version:** v0.23.1 (pinned)
* **Source:** https://github.com/ufbx/ufbx
* **Files:** `ufbx.h`, `ufbx.c`, `LICENSE`
* **License:** MIT *or* public domain (Unlicense), at your choice -- see `LICENSE`

A single-file FBX reader (binary and ASCII, FBX 3000 and newer). It is compiled
straight into the viewer, so FBX support needs no vcpkg package and adds no DLL.

`CMakeLists.txt` builds it as a small static library with
`UFBX_REAL_IS_FLOAT` defined `PUBLIC`: ufbx defaults to doubles, while the
renderer works in floats, and the setting has to match between `ufbx.c` and
every translation unit that includes `ufbx.h`.

### Updating

1. Download the new `ufbx.h` and `ufbx.c` for a specific tag from the source
   repository into this directory (plus `LICENSE` if it changed).
2. Update the version above.
3. Rebuild and load a few FBX files -- `FbxLoader.cpp` only uses the stable
   core API, but ufbx's pre-1.0 minor releases are allowed to change it.

Note: ufbx can also read `.obj`; the viewer deliberately keeps its own OBJ
loader, which already handles everything the viewer needs.

## fast_float

* **Version:** 5.0.0 (f5a3e77, 2023-05-25, pinned)
* **Source:** https://github.com/fastfloat/fast_float
* **Files:** `fast_float.h`, `LICENSE-MIT`
* **License:** MIT (upstream also offers Apache-2.0 and BSL-1.0) -- see `LICENSE-MIT`

Correctly rounded string-to-float conversion: Eisel-Lemire with an exact
fallback, the same algorithm Blender's own OBJ importer uses. Only `parseFloat()`
in `ObjLoader.cpp` uses it; integers stay on `std::from_chars`, which measured
*faster* than a hand-rolled digit loop.

It is worth a third of the whole load on a big file: MSVC's `std::from_chars`
needs ~130 ns per float on the decimals an OBJ contains, `fast_float` ~30-40 ns.
Measured against `std::from_chars` the parsed values are identical for everything
an OBJ can hold, including `nan`/`inf` and overflow (both reject it), and the
mesh hashes in `tools/README.md` do not move.

`CMakeLists.txt` exposes it as the header-only `fast_float` interface target, so
it costs no DLL and no vcpkg package.

### Updating

1. Copy the new `fast_float.h` (and its license) from a specific tag of the
   source repository into this directory.
2. Update the version above.
3. Rebuild and run `obj_loader_bench` on a couple of files -- the hashes
   recorded in `tools/README.md` must not move.

## cgltf

* **Version:** commit 85cd623 (85cd62382dfea638278962690cf515023f33ed00), which is
  1.15 plus `KHR_meshopt_compression`; go back to a tag once a newer one has it
* **Source:** https://github.com/jkuhlmann/cgltf
* **Files:** `cgltf.h`, `LICENSE`; `cgltf.c` is ours and only compiles the header
* **License:** MIT -- see `LICENSE`

Parses the JSON, finds and loads the buffers and converts accessors to floats.
`GltfLoader.cpp` runs `cgltf_validate()` on every file before reading from it, as
the accessor functions don't check bounds themselves.

## meshoptimizer

* **Version:** v1.3 (pinned)
* **Source:** https://github.com/zeux/meshoptimizer
* **Files:** `meshoptimizer.h`, `allocator.cpp`, `indexcodec.cpp`,
  `vertexcodec.cpp` and `vertexfilter.cpp` from `src/`, `LICENSE.md`
* **License:** MIT -- see `LICENSE.md`

Only the codecs, for glTF files using `EXT_meshopt_compression` or
`KHR_meshopt_compression` (what `gltfpack -c` writes).

### Updating either

1. Copy the files listed above from the new version, and update it here.
2. Rebuild and run `loader_tests`.
