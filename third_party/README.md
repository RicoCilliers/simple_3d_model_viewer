# Vendored third-party code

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
