# quirewise-pixel

Standalone raw-pixel algorithms for Quirewise in ISO C11: format conversion,
channel packing/unpacking, arbitrary-stride handling, premultiplied alpha,
affine resampling, cropping and Porter-Duff source-over compositing.

- **Version**: 1.0.0 · **ABI**: 1 · **License**: Apache-2.0
- **Dependencies**: none beyond the C standard library (pure C11; no libm
  requirement, no third-party or sibling package)
- **Public headers**: `include/quirewise/pixel/pixel.h` (ABI 1 8-bit core) and
  the additive `include/quirewise/pixel/native.h` (native sample views and
  RGBA8 preview; new symbols only, no change to the existing ABI)
- **CMake package**: `QuirewisePixel` / target `Quirewise::Pixel`
- **Libraries**: static `libquirewise_pixel.a` (or MSVC `.lib`) and shared
  `quirewise_pixel` (`libquirewise_pixel.dll` / `libquirewise_pixel.so` /
  `libquirewise_pixel.dylib`)

This repository contains no image codecs, no file I/O, no fonts, no document
model and no PDF semantics. It is self-contained and never includes or links
`quirewise-image`, `quirewise-pdf`, `quirewise-pdf-sdk`, `quirewise-cli` or a
private header. PDF path coverage, text hinting, transparency groups and soft
masks belong to the PDF raster layer; document scanning (deskew, dewarp,
perspective) belongs to the image/PDF scanning layer; neither is part of this
package.

## Build, test and install

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build
ctest --test-dir build --output-on-failure
cmake --install build --prefix "$PWD/install"
```

Shared library build: add `-DQUIREWISE_PIXEL_BUILD_SHARED=ON`. The same tests
run against the shared library.

Consume the installed package from a separate project:

```cmake
find_package(QuirewisePixel 1.0 CONFIG REQUIRED)
target_link_libraries(my_app PRIVATE Quirewise::Pixel)
```

`examples/consumer/main.c` is the direct-call example and the installed-package
consumer. It includes only `<quirewise/pixel/pixel.h>` and demonstrates
allocation, conversion, premultiplied alpha, affine sampling, cropping,
compositing and planar pack/unpack:

```sh
cmake -S examples/consumer -B consumer -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH="$PWD/install"
cmake --build consumer
./consumer/pixel_consumer
```

On Windows with the shared library, add `install/bin` to `PATH`.

`examples/native_consumer/main.c` is the installed-package consumer for the
additive native API. It includes only `<quirewise/pixel/native.h>` (which
includes `pixel.h`) and demonstrates loss refusal/authorization, 10-bit LSB
preview, a structural diagnostic and the zero-loss 8-bit path:

```sh
cmake -S examples/native_consumer -B native-consumer -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH="$PWD/install"
cmake --build native-consumer
./native-consumer/pixel_native_consumer
```

## Release archives

`tools/make_release.py build-all` produces deterministic archives for six
release classes: a source snapshot, a static package, a shared package, a
public-header archive, a CMake package archive and the outer `SHA256SUMS`.
Each archive carries its own per-file manifest; `verify` checks the outer
manifest, every inner manifest and archive hygiene, and rejects any missing,
modified, unlisted or internal-path entry. See
[docs/usage.md](docs/usage.md#release-packaging-and-checksums).

## Public API

The ABI 1 8-bit core is declared in `include/quirewise/pixel/pixel.h`; the
additive native sample view/preview contract is declared in
`include/quirewise/pixel/native.h` (both installed). Summary:

| Group | Functions |
|---|---|
| Version / status | `qwpixel_abi_version`, `qwpixel_version_string`, `qwpixel_status_name` |
| Formats / validation | `qwpixel_format_channels`, `qwpixel_format_has_alpha`, `qwpixel_format_is_premultiplied`, `qwpixel_image_is_valid` |
| Options | `qwpixel_options_init`, `qwpixel_sample_options_init`, `qwpixel_composite_options_init` |
| Ownership | `qwpixel_image_alloc`, `qwpixel_image_alloc_ex`, `qwpixel_image_release` |
| Conversion / alpha | `qwpixel_convert`, `qwpixel_premultiply`, `qwpixel_unpremultiply` |
| Channels | `qwpixel_unpack`, `qwpixel_pack` |
| Geometry | `qwpixel_crop`, `qwpixel_sample_affine` |
| Compositing | `qwpixel_composite` |
| Native views (`native.h`) | `qwpixel_native_buffer_init`, `qwpixel_native_validate`, `qwpixel_native_preview`, `qwpixel_native_preview_options_init`, `qwpixel_native_preview_report_init`, `qwpixel_native_diagnostic_init`, `qwpixel_native_diagnostic_reason_name` |

Types: `QwPixelImage`, `QwPixelPlane`, `QwPixelAffine`, `QwPixelFormat`
(`GRAY8`, `RGB24`, `RGBA32`, `RGBA32_PREMUL`), `QwPixelStatus`,
`QwPixelOptions`, `QwPixelSampleOptions`, `QwPixelCompositeOptions`,
`QwPixelSampleMode`, `QwPixelEdgeMode`, `QwPixelCancelFn`; native additions:
`QwPixelNativeBuffer`, `QwPixelNativePlane`, `QwPixelNativePreviewOptions`,
`QwPixelNativePreviewReport`, `QwPixelNativeDiagnostic`,
`QwPixelSampleKind`, `QwPixelChannelRole`, `QwPixelColorSpace`,
`QwPixelNativeLoss` and the policy/diagnostic enums in `native.h`.

### Native sample views and RGBA8 preview (additive, ABI 1)

`native.h` adds a caller-owned, borrowed, read-only native view
(`QwPixelNativeBuffer`) and a separate preview conversion; it does not change
the four legacy formats, old symbols, layouts or rounding. A view describes:
sample kind/container/valid bits (8/10/12/16/32-bit unsigned and IEEE f16/f32),
channel count and roles (GRAY/RGB/A, CMYK, YCbCr, EXTRA), plane count/height/
offset/row stride, alignment, endianness, alpha association, color space and
an optional opaque ICC byte range, plus the complete `data`/`byte_size` range
and ownership (borrowed). ICC data is never parsed or applied (no Color
dependency).

`qwpixel_native_validate` checks the full layout with 64-bit checked
arithmetic: row bytes, stride, plane offsets/extents, overlap, alignment,
valid-bit/container combinations, endian and channel semantics. Its optional
diagnostic is specific (reason, plane/channel, offset, value, limit, static
detail). Legal layouts not supported by this revision return `UNSUPPORTED`.

`qwpixel_native_preview` returns a new tight straight RGBA8 `QwPixelImage`
(caller releases with `qwpixel_image_release`); the native view is never
written and the output is never used as native storage. Preview policies:

- integer: `round(v*255/(2^valid_bits-1))` (round-half-up); GRAY replicated;
  premultiplied RGB un-premultiplied at native precision first;
- CMYK: explicit `QW_PIXEL_NATIVE_CMYK_POLICY_NAIVE` (no ICC), per-channel
  `(1-C)(1-K)` etc.; YCbCr: explicit
  `QW_PIXEL_NATIVE_YCBCR_POLICY_BT601_FULL`; an unspecified or other policy is
  refused rather than guessed;
- float: linear-light in [0,1], clamped and sRGB-encoded (exact threshold
  table, no libm); alpha rounded linearly; NaN/+-Inf rejected with
  `NONFINITE`; finite HDR/out-of-range clamped with `FLOAT_CLAMPED`; float
  premultiplied colour is un-premultiplied; extras are dropped, ICC is not
  applied;
- every loss bit (precision, alpha un-premultiply, extra channel dropped,
  colour transform, colour transfer, profile ignored, float clamp) is
  reported and must be authorized in `loss_allowance`; otherwise preview
  refuses with `LOSS_NOT_ALLOWED` and no pixels. Unknown allowance bits are
  invalid. The report carries policies, dropped-channel count, source pixels,
  clamped-sample count and valid bits.

Budgets (`max_pixels`/`max_bytes`, same defaults) bound the RGBA8 output and
are checked before allocation. Cancellation polls before each source row in
the float pre-scan and each output row (and in allocation); cancellation
releases any partial preview and leaves the output zero. Validation, NaN/Inf,
policy, loss-authorization, overflow and budget failures never partially write
the preview or native data. Native width/height use the existing 32768
per-side limit; packed non-byte containers and 1/2/4-bit packing are not part
of this revision (10/12-bit values use valid_bits in a 16-bit container, LSB
or MSB aligned). Full contract: `native.h` and [docs/usage.md](docs/usage.md#native-sample-views-and-preview).

### Storage contract

- 8 bits per channel; `GRAY8` (1), `RGB24` (3), `RGBA32` (4, straight alpha),
  `RGBA32_PREMUL` (4, premultiplied alpha, `R',G',B' <= A`).
- Row-major, top-down; pixel `(x,y)` covers `[x,x+1) x [y,y+1)` with centre
  `(x+0.5, y+0.5)`; source image covers `[0,W] x [0,H]`.
- `stride >= width * channels`; `size == stride * height`; input padding is
  ignored; every output row's padding is written as zero. Width and height are
  at most 32768. Source and destination buffers must not overlap (no in-place
  mode).
- Library allocations come from the C heap and are released with
  `qwpixel_image_release` (NULL-safe, double-release safe). Operations with a
  caller-provided destination never allocate.

### Rounding and error bounds

All integer operations are exact and platform-independent with round-half-up:

| Operation | Rule |
|---|---|
| Luma `RGB24 -> GRAY8` | `Y = (77R + 150G + 29B + 128) >> 8` (integer BT.601 weights 77/150/29; `(v,v,v) -> v`; pure green 255 -> 149) |
| Premultiply | `P = (C*A + 127) / 255` |
| Unpremultiply | `A == 0 ? 0 : min(255, (P*255 + A/2) / A)` |
| Composite | integer source-over formulas in the public header, alpha `(D+127)/255` |
| Sampling output | `double` accumulation, `clamp(floor(v*255 + 0.5), 0, 255)` |

Premultiply error bounds (exhaustively verified over all 65,536 `(C,A)` pairs):

- `|P - C*A/255| <= 0.498039` code (< 0.5 code, < 0.196% of full scale).
- Unpremultiply of a canonical `P <= A` has rounding error `<= 0.5` code.
- Straight -> premultiplied -> straight round-trip error for alpha `A >= 1` is at
  most `ceil((255-A)/(2A))` codes: `A=1 -> 127`, `A=2 -> 64`, `A=8 -> 16`,
  `A=32 -> 4`, `A=64 -> 2`, `A>=128 -> 1`, `A=255 -> 0`. For `A=0` the colour is
  discarded by definition.
- A premultiplied round trip is lossless for `A=255` and lossy by the bound
  above for `0 < A < 255`; use it for filtering/compositing, not as a lossless
  storage codec. `RGBA32_PREMUL -> RGBA32_PREMUL` and `RGBA32 -> RGBA32` copies
  are byte-exact.

`qwpixel_convert` drops an alpha channel only when that is lossless (every
source pixel `A == 255`). If any pixel has `A < 255`, converting an
alpha-bearing source to `GRAY8`/`RGB24` returns `QW_PIXEL_ERR_UNSUPPORTED` and
writes nothing; use `qwpixel_composite` to flatten partial alpha explicitly.
`qwpixel_sample_affine` always requires an alpha destination for an
alpha-bearing source (`UNSUPPORTED` otherwise), because filtering can create
partial coverage.

### Sampling semantics

`qwpixel_sample_affine` maps destination continuous coordinates to source
continuous coordinates through `sx = m00*dx + m01*dy + m02`,
`sy = m10*dx + m11*dy + m12` with destination pixel centres at `(x+0.5, y+0.5)`.

- `NEAREST`: `floor(sx), floor(sy)`; exact pixel conversion.
- `BILINEAR`: one bilinear sample at the destination pixel centre; neighbour
  indices clamp to the border. Recommended for magnification.
- `AREA`: coverage filter, recommended for minification.
  - Axis-aligned matrix (`(m01 == 0 && m10 == 0)` or `(m00 == 0 && m11 == 0)`):
    exact box average over the destination pixel's source footprint
    (`width = |m00| + |m01|`, `height = |m10| + |m11|`, centred on `(sx, sy)`).
  - Rotated/sheared matrix: adaptive bilinear supersampling with
    `nx = clamp(ceil(hypot(m00,m10)), 1, 16)`,
    `ny = clamp(ceil(hypot(m01,m11)), 1, 16)`, and `nx, ny >= 4` for boundary
    pixels, mirroring the first-party PDF raster resampler (`pdf_resample.c`).
  - For a 2x axis-aligned magnification, AREA reduces to block replication;
    use BILINEAR for smooth magnification.
- `QW_PIXEL_EDGE_CLAMP` replicates the border; `QW_PIXEL_EDGE_TRANSPARENT`
  treats outside source as transparent (zero colour/alpha, weight still counted
  so alpha becomes the covered fraction and straight colour is normalised by
  covered alpha — never darkened).
- All filtering is done in premultiplied colour space: a fully transparent
  sample never tints opaque neighbours, regardless of its stored RGB bytes, so
  opaque edges do not acquire black or white fringes.

### Alignment with the Quirewise PDF raster resampler

The AREA path intentionally follows the generic core of the first-party PDF
raster filter (`raster/src/pdf_resample.c`), without any PDF-only features
(soft masks, decode arrays, DeviceCMYK, bilevel, transparency groups, page
compositing). An offline comparison (not part of this build, tests or release)
over 6 source images x 11 transforms (identity, 2x/4x upscale, 2x/4x/1.5x
downscale, half-pixel translation, 90-degree rotation, 30-degree rotation,
shear, 25-degree rotation at 1.8x) gave:

| Comparison | Exact cases | Max abs diff | Worst mean abs diff |
|---|---|---|---|
| Pixel AREA vs PDF reference adaptive filter | 56 / 66 | 1 code | 0.107 |
| Pixel BILINEAR vs pure point-bilinear reference | 56 / 66 | 1 code | 0.034 |
| Pixel BILINEAR vs PDF reference adaptive filter | 16 / 66 | 255 codes at hard edges | 90.17 |

Interpretation for integrators: map the PDF general/box filter path to the
AREA mode, and use BILINEAR only where a single centre bilinear sample is
intended (the PDF raster resampler's interior magnification branch). The
1-code differences come
from floating-point summation order and boundary rounding; they are
deterministic per build. Bit-exact cross-platform equality is claimed only for
the integer operations, not for the fractional bilinear/area path.

## Capability matrix

Status vocabulary: `已实现并实测` (implemented and exercised), `已实现未实测`
(implemented, not exercised in this environment), `仅探测` (not applicable
here: there are no probe-only operators), `不支持` (not provided; rejected or
absent), `占位` (none in this package). `后续扩展` is the extension backlog,
not a sixth implementation state. Pixel is an operator library, not a format
codec; the format-level probe/parse/decode/encode/animation/multipage matrices
live in the Image and codec package documentation.

| Capability / operator | Status | Details and limits | Evidence |
|---|---|---|---|
| GRAY8 / RGB24 / RGBA32 / RGBA32_PREMUL layout | 已实现并实测 | 8-bit channels, top-down, arbitrary stride, `size == stride*height`; width/height <= 32768 | `tests/pixel_test.c` (`test_layout`), header validation |
| Stride handling and zeroed output padding | 已实现并实测 | Input padding ignored; output padding zeroed for every operation including rows outside a composite rectangle | pixel, sample, composite, fuzz tests |
| Allocation / release / ownership | 已实现并实测 | C heap, zero-initialised; NULL-safe and double-release-safe; failures reset output | `test_alloc`, `test_finish`; consumer |
| Budgets and cancellation | 已实现并实测 | Defaults 20,000,000 pixels / 80,000,000 bytes; explicit overrides; cancel polled for alloc, per sampling/composite row | `test_alloc`, `test_budget_cancel_errors`, `test_cancel`, fuzz |
| Format conversion | 已实现并实测 | All supported pairs; GRAY/RGB/RGBA; premul <-> straight; luma; opaque alpha drop; partial alpha -> non-alpha rejected | `test_convert_luma`, `test_convert_formats`, `test_convert_errors` |
| Premultiply / unpremultiply | 已实现并实测 | Exact integer rules; error bounds exhaustively checked over 65,536 pairs | `test_premultiply_error`, `test_convert_formats` |
| Planar unpack / pack | 已实现并实测 | 1/3/4 planes in channel order; arbitrary plane strides; padding zeroed; overlap rejected | `test_pack_unpack`, fuzz |
| Crop | 已实现并实测 | Strict in-bounds rectangle; same format; no partial crop | `test_crop_stride`, fuzz |
| Composite (source-over) | 已实现并实测 | Any source/destination formats, offsets clipped, opacity 1..255, premultiplied destinations, integer formulas | `composite_test.c` hand vectors, clipping, cancellation, fuzz |
| Affine sampling: nearest | 已实现并实测 | Exact pixel conversion; clamp / transparent edges | `sample_test.c` identity, upscale, rotation, shear, translate |
| Affine sampling: bilinear | 已实现并实测 | Centre bilinear; premultiplied filtering; clamp / transparent edges | `sample_test.c` hand tables, alpha edges, W-reference comparison |
| Affine sampling: area/coverage | 已实现并实测 | Exact box for axis-aligned; adaptive supersampling for rotation/shear; transparent/clamp edges | `sample_test.c` downscale, rotation, no-fringe, banding, W-reference comparison |
| No black/white fringes from transparent samples | 已实现并实测 | 30-degree rotation of an opaque square over transparent black and transparent white backgrounds yields identical RGB/alpha and exact source colour at every covered pixel | `test_no_black_white_fringes` |
| Banding consistency | 已实现并实测 | Horizontal and vertical band outputs are byte-identical to the corresponding full-image region | `test_banding` |
| Determinism | 已实现并实测 | Same build/input repeats produce identical bytes; checksums pinned by tests and benchmark | `pixelbench`, tests |
| 16-bit / float / packed 1/2/4-bit / 10/12-bit samples | 不支持 | Only 8-bit channel formats are in ABI 1; not accepted on input (no such format enum) | capability matrix, extension list |
| BGR/BGRA/ARGB or planar YUV/4:2:x layouts | 不支持 | Channel order is R,G,B,A (or grey); codec adapters convert before calling this library | extension list |
| ICC / colour management / linear-light gamma | 不支持 | No colour management; integer RGB/GRAY values are handled as-is | header, extension list |
| Other Porter-Duff operators and separable blend modes | 不支持 | Only source-over; PDF blend modes, knockout and transparency groups belong to the PDF raster layer | extension list |
| Bicubic / Lanczos / mipmap filters | 不支持 | Nearest, bilinear and area/coverage only | extension list |
| Wrap / mirror edge modes | 不支持 | Clamp and transparent only | extension list |
| Dithering, SIMD, multi-threaded sampling | 不支持 | Scalar C11 loops; no global state, independent calls may run concurrently | extension list |
| In-place operations / overlapping buffers | 不支持 | Overlap is rejected with `INVALID_ARGUMENT` | header, tests |
| Custom allocator hooks | 不支持 | C heap in ABI 1; `qwpixel_image_release` is the supported release path | extension list |
| Image codecs, containers, file I/O | 不支持 | Out of scope; see the format codec repositories | README scope |
| PDF path coverage, text hinting, transparency groups, soft masks | 不支持 | Deliberately PDF-only; not part of this package | README scope, migration doc |
| Document scan correction (deskew/dewarp/perspective) | 不支持 | Belongs to the image/PDF scanning layer; the old Image scan code is not migrated here | migration doc, extension list |

### Extension list (kept open after this release)

Priority order for future work; these are not part of ABI 1 and are not
required by the current Quirewise consumers:

1. **P1 — more compositing**: Porter-Duff copy/clear/destination-over/source-in/
   source-out/atop/xor, plus separable blend modes (multiply, screen, overlay,
   darken, lighten, etc.) as explicit operators; PDF-specific knockout/groups
   remain outside this package.
2. **P1 — resampling kernels**: bicubic, Lanczos-2/3, mipmap/pyramid
   downsampling, and an explicit `RESAMPLE_FAST` path; optional separable
   prefilter for large minification ratios.
3. **P1 — colour and precision**: linear-light (sRGB decode/encode) option for
   filtering/compositing; 16-bit per channel and float32 formats; premultiplied
   16-bit storage.
4. **P1 — storage/layout**: planar YUV (4:2:0/4:2:2/4:4:4), BGR/BGRA/ARGB
   orders as explicit formats, and channel swizzle.
5. **P2 — edges and regions**: WRAP/MIRROR edge modes; region-of-interest
   sampling destination sub-rectangle and tiled/banded API with explicit
   offset/total parameters (the current API is already band-consistent via
   matrix translation).
6. **P2 — performance/embedding**: SIMD (SSE2/AVX2/NEON) kernels behind a
   runtime or build switch; custom allocator hooks; in-place/overlap support
   where safe; multithreaded row dispatch for very large images.
7. **P2 — robustness**: wider fuzzing with sanitizers on Linux/macOS, 32-bit
   builds, and cross-platform byte-exactness tests for the fractional paths.

## Verification status

Verification performed locally on Windows x64 (MinGW-w64 GCC 15.2.0, CMake
3.29.2, Ninja 1.12.0, Zig CC 0.17.1 for static/shared builds, CTest and
header compilation):

- Static build: 5/5 CTest suites pass (core, sampling, composite, fuzz smoke,
  native).
- Shared build: 5/5 CTest suites pass; DLL exports 28 `qwpixel_*` functions
  (21 legacy ABI 1 symbols unchanged + 7 additive native symbols) and imports
  only `KERNEL32.dll` and `msvcrt.dll`.
- Installed static and shared consumers build with only the installed public
  headers and the `QuirewisePixel` CMake package and run successfully:
  `examples/consumer` (`pixel.h`) and `examples/native_consumer` (`native.h`).
- The installed headers compile standalone with GCC. Earlier Zig CC 0.17.1
  static/shared verification covered the pre-native 4/4 suites and `pixel.h`;
  the new `native.h`/native test was not rerun with Zig CC in this revision.
  The PE timestamp-suppression flag is applied only when CMake's
  `CheckLinkerFlag` probe confirms the active linker accepts it.
- `python tools/make_release.py build/verify/verify-bundle` builds
  deterministic archives and verifies both the top-level `SHA256SUMS` and the
  per-file manifest inside each bundle; tampered archives are rejected.

Not verified locally: MSVC, clang, Linux and macOS CTest runs (covered by the
CI workflow definitions but not executed on this machine), ASan/LSan/UBSan
runs, 32-bit builds, and byte-exactness of fractional bilinear/area outputs
across compilers and architectures. These are recorded as open verification
items; the repository's CI workflow is the intended gate.

## Versioning and ABI

`QUIREWISE_PIXEL_VERSION_*` is semantic-versioned; `QUIREWISE_PIXEL_ABI_VERSION`
is bumped for incompatible changes to declarations or the storage/rounding
contract. `qwpixel_abi_version()` reports the version compiled into the linked
library; compare it with the header constant to detect a mismatched library.
The integer operations are exact across platforms; the fractional resampling
path is deterministic per build and input but not promised bit-identical across
compilers/architectures.

## Repository layout

```
include/quirewise/pixel/pixel.h   public C11 header (installed)
src/                              implementation (not installed)
tests/                            self-contained C tests (hand vectors)
examples/consumer/                direct-call example + installed consumer
tools/pixelbench.c                deterministic microbenchmark
tools/make_release.py             deterministic archive + SHA256SUMS tooling
docs/                             usage, capability matrix, migration map
cmake/QuirewisePixelConfig.cmake.in
.github/workflows/                CI and release packaging workflows
```

See [docs/usage.md](docs/usage.md), [docs/capability-matrix.md](docs/capability-matrix.md)
and [docs/migration-from-image.md](docs/migration-from-image.md).
