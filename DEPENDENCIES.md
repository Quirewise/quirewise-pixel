# Dependencies

`quirewise-pixel` is a self-contained first-party C11 implementation. It has
**no third-party, sibling-package or system dependency** beyond the C standard
library (C11 headers and the C runtime that provides `malloc`/`calloc`/`free`).
It does not link `libm`; the resampling code uses only `+ - * /` on `double`
and integer comparisons.

## Direct dependencies

| Package | Version | License | Used for |
|---|---|---|---|
| (none) | — | — | — |

## Build and runtime requirements

- A C11 compiler (GCC, Clang, MSVC or Zig CC).
- CMake >= 3.21 and a generator (Ninja or Makefiles/Visual Studio).
- Python >= 3.8 only for the optional release tooling (`tools/make_release.py`)
  and CI packaging; not required to build, test or use the library.

The installed CMake package `QuirewisePixel` has no `find_dependency()` calls;
its config file only includes `QuirewisePixelTargets.cmake`.

## Prohibited reverse dependencies

`quirewise-pixel` does not include, link, configure or test against
`quirewise-image`, `quirewise-pdf`, `quirewise-pdf-sdk`, `quirewise-cli`,
`quirewise-types`, any codec repository or any local internal planning
directory. It contains no codec, container or font code and no generated
table. The dependency direction is one-way: Image/PDF/SDK/CLI/sequence layers
may consume `quirewise-pixel`; `quirewise-pixel` never consumes them.

The public header depends only on `<stddef.h>` and `<stdint.h>`. It does not
include `quirewise-types` or any sibling header; status codes use the same
numeric values as the wider Quirewise taxonomy so adapters can map them without
a translation table.

## Provenance

The algorithms are original C11 implementations informed by first-party
Quirewise code (Apache-2.0, Copyright (c) 2026 Quirewise contributors):

- Image `2a3c34121142dd0a7f355fdda22af525e07bc408` helpers for layout/stride
  validation, integer source-over blending, component packing, bilinear
  sampling and rotation (see `docs/migration-from-image.md`).
- PDF raster resampler `raster/src/pdf_resample.c` at commit
  `05001e2f74afeef3eaa2a2f961a213be51293e8e` as the semantic reference for
  premultiplied filtering, axis-aligned box integration and adaptive
  supersampling.

No file from those repositories is copied into this repository; all public
interfaces and storage/rounding contracts are defined by this package's own
header. See `LICENSE` and `docs/migration-from-image.md`.

## Offline tools used only for verification (not dependencies)

- The first-party PDF raster resampler's generic `pdf_resample.c` core was
  compiled as an offline reference
  program for pixel comparison. The reference program, its output and its
  build are not part of this repository, build, tests or release bundle.
- Zig CC 0.17.1 was used locally to confirm the installed public header
  compiles as strict C11. It is not a build or runtime dependency.
