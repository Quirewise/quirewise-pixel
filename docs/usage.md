# Using quirewise-pixel

The public contract is `include/quirewise/pixel/pixel.h`; this guide shows the
intended call patterns, error handling and integration notes. The exact
storage, coordinate, alpha and rounding rules are in the header comment.

## Build and install

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build
ctest --test-dir build --output-on-failure
cmake --install build --prefix "$PWD/install"
```

Options:

| Option | Default | Meaning |
|---|---|---|
| `QUIREWISE_PIXEL_BUILD_SHARED` | `OFF` | Build `quirewise_pixel` as a shared library |
| `QUIREWISE_PIXEL_BUILD_EXAMPLES` | `ON` | Build the in-tree `pixel_consumer` example |
| `QUIREWISE_PIXEL_BUILD_BENCH` | `ON` | Build `pixelbench` |
| `BUILD_TESTING` | `ON` | Build and register the CTest suites |

The installed prefix contains two public headers
(`include/quirewise/pixel/pixel.h` and the additive
`include/quirewise/pixel/native.h`), the library, and
`lib/cmake/QuirewisePixel/`. `src/` is never installed.

## Consumer project

```cmake
cmake_minimum_required(VERSION 3.21)
project(my_consumer C)
find_package(QuirewisePixel 1.0 CONFIG REQUIRED)
add_executable(my_consumer main.c)
target_link_libraries(my_consumer PRIVATE Quirewise::Pixel)
```

```c
#include <quirewise/pixel/pixel.h>

int main(void) {
    QwPixelImage image;
    if (qwpixel_image_alloc(&image, 4, 2, QW_PIXEL_RGBA32, 0) != QW_PIXEL_OK)
        return 1;
    /* fill image.pixels ... */
    qwpixel_image_release(&image);
    return 0;
}
```

For the shared build on Windows, put `<prefix>/bin` on `PATH`; the installed
CMake target propagates the import-library link and the `QUIREWISE_PIXEL_SHARED`
definition automatically.

## Native sample views and preview

`native.h` is the additive A1-D1 contract for raw native samples; it does not
change the 8-bit ABI. A `QwPixelNativeBuffer` is a borrowed read-only view of
caller-owned bytes. Describe sample kind/container/valid bits, channel roles,
planes (1 interleaved or fully planar), per-plane offset/stride/height/channels,
alignment, endian, alpha association, colour space, optional opaque ICC bytes,
and the complete `data`/`byte_size` range. `qwpixel_native_validate` returns a
specific diagnostic on failure; `qwpixel_native_preview` allocates a separate
straight RGBA8 `QwPixelImage` and never modifies the native view.

```c
#include <quirewise/pixel/native.h>

static int preview_gray10(const uint16_t *words, QwPixelImage *out) {
    QwPixelNativeBuffer view;
    QwPixelNativePreviewOptions options;
    QwPixelNativePreviewReport report;
    QwPixelNativeDiagnostic diag;
    QwPixelStatus status;

    qwpixel_native_buffer_init(&view);
    view.data = (const uint8_t *)words; view.byte_size = 4u * 2u;
    view.width = 4u; view.height = 1u; view.channel_count = 1u;
    view.channel_roles[0] = QW_PIXEL_CHANNEL_GRAY;
    view.sample_kind = QW_PIXEL_SAMPLE_UINT;
    view.container_bits = 16u; view.valid_bits = 10u; /* LSB-aligned default */
    view.endian = QW_PIXEL_ENDIAN_LITTLE;
    view.plane_count = 1u;
    view.planes[0].offset = 0u; view.planes[0].stride = 8u;
    view.planes[0].height = 1u; view.planes[0].channels = 1u;
    view.alignment_bytes = 2u;
    view.color_space = QW_PIXEL_COLOR_SPACE_GRAY;
    view.alpha_association = QW_PIXEL_ALPHA_NONE;
    view.ownership = QW_PIXEL_NATIVE_OWNERSHIP_BORROWED;

    qwpixel_native_preview_options_init(&options);
    /* 10-bit -> 8-bit preview is a precision loss; authorize it explicitly. */
    options.loss_allowance = (uint32_t)QW_PIXEL_NATIVE_LOSS_PRECISION;
    qwpixel_native_preview_report_init(&report);
    qwpixel_native_diagnostic_init(&diag);
    status = qwpixel_native_preview(&view, out, &options, &report, &diag);
    if (status != QW_PIXEL_OK) {
        /* diag.reason / diag.detail identify invalid layout, NaN/Inf, policy,
         * loss authorization, budget or cancellation; out is zero. */
        return (int)status;
    }
    /* out is a tight straight RGBA8 QwPixelImage; release with
     * qwpixel_image_release(out).  report.loss_flags is PRECISION here. */
    return 0;
}
```

Preview policies are fixed and explicit: integer samples use round-half-up
`v*255/(2^valid_bits-1)`; premultiplied RGB is un-premultiplied at native
precision first; float samples are clamped linear-light and sRGB-encoded (NaN
and ±Inf are rejected; finite HDR is clamped and reported); CMYK needs
`QW_PIXEL_NATIVE_CMYK_POLICY_NAIVE` and YCbCr needs
`QW_PIXEL_NATIVE_YCBCR_POLICY_BT601_FULL`; EXTRA channels are dropped and an
ICC profile is ignored, both with explicit loss bits. Every loss bit must be
authorized in `loss_allowance` or preview refuses with `LOSS_NOT_ALLOWED` and
no pixels. Budgets (`max_pixels`/`max_bytes`) default to the existing 20M
pixels/80M bytes and bound the RGBA8 output; cancellation poll boundaries and
the zero-output-on-failure contract are in `native.h`.

Width/height use the existing 32768 per-side limit. 10/12-bit samples are
expressed as `valid_bits` in a 16-bit container (LSB or MSB aligned); packed
non-byte containers and native-precision editing are not part of this revision.
The full list of limits is in [capability-matrix.md](capability-matrix.md).

## Error handling

All status-returning functions return `QW_PIXEL_OK` (0) on success and a
negative `QwPixelStatus` on failure:

| Code | Value | Typical cause |
|---|---|---|
| `QW_PIXEL_ERR_INVALID_ARGUMENT` | -1 | NULL argument, bad layout (`stride`/`size`/dimensions/format), mismatched dimensions/formats, overlap, crop out of range, bad `struct_size`, bad matrix (NaN/Inf), unknown mode/edge |
| `QW_PIXEL_ERR_OUT_OF_MEMORY` | -2 | `malloc`/`calloc` failure in `qwpixel_image_alloc_ex` |
| `QW_PIXEL_ERR_UNSUPPORTED` | -5 | Alpha would be dropped (`convert` with any `A<255`; sampling with an alpha source and non-alpha destination), wrong format pair for premultiply/unpremultiply |
| `QW_PIXEL_ERR_RESOURCE_LIMIT` | -11 | Pixel/byte budget exceeded (allocation or sampling destination) |
| `QW_PIXEL_ERR_CANCELLED` | -12 | Cancel callback returned nonzero |
| `QW_PIXEL_ERR_INTERNAL` | -14 | Reserved; not returned by the current implementation |

`qwpixel_status_name()` maps a status to a stable token. Numeric values match
the wider Quirewise `QwStatus` taxonomy (`quirewise-types/status.h`), so
adapters can pass codes through without a table.

Ownership rules:

- `qwpixel_image_alloc/_ex`: on any failure `*out` is reset to all zero; on
  success the caller owns `pixels` and must call `qwpixel_image_release`.
- Operations with a caller-provided destination validate arguments, layout,
  budgets and pre-start cancellation before writing. If cancellation is
  observed before a later row, earlier rows may already be written; discard
  the destination on `QW_PIXEL_ERR_CANCELLED`. No output is ever written out of
  the destination's `[pixels, pixels + size)` range.
- Output row padding is zeroed on every operation, including rows outside a
  composite rectangle.

## Conversions and alpha

```c
/* Lossless conversions. */
qwpixel_convert(&gray, &rgb);                  /* grey replicated */
qwpixel_convert(&rgb, &rgba);                  /* alpha 255 */
qwpixel_convert(&rgba, &premul);               /* premultiply */
qwpixel_unpremultiply(&premul, &straight);      /* straighten */

/* Rejected: partial alpha cannot be dropped silently. */
status = qwpixel_convert(&rgba_with_alpha, &rgb);  /* UNSUPPORTED */

/* Explicit flatten over a chosen background. */
QwPixelImage background;
qwpixel_image_alloc(&background, w, h, QW_PIXEL_RGB24, 0);
memset(background.pixels, 255, background.size);   /* white */
qwpixel_composite(&background, &rgba_with_alpha, 0, 0, NULL);
```

`qwpixel_convert` allows alpha -> GRAY8/RGB24 only when every source pixel has
`A == 255`; this is lossless and makes `RGB24 -> RGBA32 -> RGB24` round-trip
exactly. `qwpixel_premultiply` requires `RGBA32 -> RGBA32_PREMUL`;
`qwpixel_unpremultiply` requires `RGBA32_PREMUL -> RGBA32`. Both use the exact
integer rules and documented error bounds; do not use a premultiplied round
trip as a lossless storage codec for partial alpha.

A sample of the rounding semantics:

- `(200,100,50,128) -> premul (100,50,25,128) -> straight (199,100,50,128)`
  (R differs by 1; alpha preserved).
- `(255,0,0,128)` over opaque `(0,0,255,255)` -> `(128,0,127,255)`.
- `(0,255,0,128)` over `(0,0,255,128)` -> `(0,170,85,192)`.
- `(255,0,0,128)` over premultiplied `(100,50,25,128)` -> `(178,25,12,192)`.

## Strides, packing and cropping

All operations accept arbitrary valid strides on both source and destination,
so rows can be embedded in larger buffers without copying. Output padding is
zeroed, which makes images byte-comparable regardless of destination stride.

```c
QwPixelPlane planes[4];
/* each plane: data, stride >= width, size == stride*height */
qwpixel_unpack(&rgba, planes, 4);   /* R,G,B,A planes */
qwpixel_pack(planes, 4, &rgba_out); /* interleave back */

/* Strict in-bounds crop: no partial crop, no implicit fill. */
qwpixel_crop(&source, &crop, 12, 8, 64, 48);
```

`qwpixel_crop` requires `x >= 0`, `y >= 0`, `x + width <= source.width`,
`y + height <= source.height`, matching format and exact destination size.
Out-of-range rectangles return `INVALID_ARGUMENT` and write nothing.

## Compositing

`qwpixel_composite(dst, src, x, y, options)` composites `src` over `dst` at
offset `(x, y)` with Porter-Duff source-over. Source and destination may use
any supported format. Offsets are clipped on all sides; negative and
out-of-range offsets are valid. `options->opacity` in `1..255` scales the
source alpha; `0` selects the default `255`. A fully transparent effective
source leaves destination pixels bit-exact unchanged. `src` and `dst` must not
overlap.

For premultiplied destinations the implementation uses a direct premultiplied
formula that avoids an unpremultiply/re-premultiply round trip; its result can
differ by one code from converting through straight form.

## Affine sampling

The matrix maps destination continuous coordinates to source continuous
coordinates:

```
sx = m00*dx + m01*dy + m02
sy = m10*dx + m11*dy + m12
```

Destination pixel `(x,y)` has its centre at `(dx,dy) = (x+0.5, y+0.5)`; source
pixel `(i,j)` covers `[i,i+1) x [j,j+1)` with centre `(i+0.5, j+0.5)`.

Common matrices (W x H source, Wd x Hd destination):

| Operation | Matrix (`m00,m01,m02, m10,m11,m12`) |
|---|---|
| Identity | `(1, 0, 0, 0, 1, 0)` |
| Exact 2x upscale | `(0.5, 0, 0, 0, 0.5, 0)` |
| Exact 2x downscale | `(2, 0, 0, 0, 2, 0)` |
| 90-degree clockwise rotation (WxH -> HxW) | `(0, 1, 0, -1, 0, H)` |
| Rotation by angle a about centre | `(c, s, W/2 - c*W/2 - s*H/2, -s, c, H/2 + s*W/2 - c*H/2)` with `c=cos a`, `s=sin a` |
| Shear (x' = x + k*y), centred | `(1, k, -k*H/2, 0, 1, 0)` |
| Translation by (tx, ty) source pixels | `(1, 0, tx, 0, 1, ty)` |

Choosing a mode:

- `QW_PIXEL_SAMPLE_NEAREST`: fastest; exact pixel conversion; blocky.
- `QW_PIXEL_SAMPLE_BILINEAR`: smooth magnification; one bilinear sample at
  the centre. Do not use it as a replacement for the PDF raster resampler's
  general filter on rotated/downscaled content.
- `QW_PIXEL_SAMPLE_AREA`: coverage filter. Exact box average for axis-aligned
  matrices; adaptive bilinear supersampling for rotated/sheared matrices
  (matching the first-party PDF raster resampler's generic core). Use for all
  minification and for general affine transforms that must align with the
  PDF raster resampler.

`QW_PIXEL_EDGE_TRANSPARENT` is usually what rotated content wants: outside
source contributes no colour/alpha, alpha becomes the covered fraction, and
straight colour is normalised by covered alpha (no dark fringe).
`QW_PIXEL_EDGE_CLAMP` replicates border pixels instead.

Example: rotate an RGBA image 30 degrees on a transparent canvas:

```c
double c = 0.86602540378443864676, s = 0.5;
QwPixelAffine m = {c, s, W/2.0 - c*W/2.0 - s*H/2.0,
                   -s, c, H/2.0 + s*W/2.0 - c*H/2.0};
QwPixelSampleOptions opt;
qwpixel_sample_options_init(&opt);
opt.mode = QW_PIXEL_SAMPLE_AREA;
opt.edge = QW_PIXEL_EDGE_TRANSPARENT;
qwpixel_sample_affine(&src, &dst, &m, &opt);
```

Banding: sampling is pointwise per destination pixel with no cross-row state.
To render a destination in bands, shift the matrix by the band origin
(`m02 += m01*y0`, `m12 += m11*y0` for horizontal bands; `m02 += m00*x0`,
`m12 += m10*x0` for vertical bands). The band output is byte-identical to the
corresponding full-image region.

For PDF integration: invert the device-space image transform to obtain `(u,v)`
in the unit square, then use `sx = u*W`, `sy = v*H` with the top-down row
orientation. This library itself has no PDF knowledge.

## Budgets and cancellation

```c
QwPixelOptions alloc_opts;
qwpixel_options_init(&alloc_opts);
alloc_opts.max_pixels = 8 * 1024 * 1024;
alloc_opts.max_bytes = 32 * 1024 * 1024;
alloc_opts.cancel = my_cancel;          /* int (*)(void *), nonzero = stop */
alloc_opts.cancel_context = &ctx;
qwpixel_image_alloc_ex(&image, w, h, QW_PIXEL_RGBA32, 0, &alloc_opts);
```

Defaults when fields are zero: `max_pixels = 20,000,000`, `max_bytes = 4 *
max_pixels` (80,000,000). Dimensions are always capped at 32768. Sampling
budgets apply to the destination image; allocation budgets apply before the
allocation is attempted. Cancellation is polled before allocation (and again
after a successful allocation), and before each destination row for sampling
and compositing. A single row is not interrupted mid-row; use bands if finer
cancellation is needed.

## Release packaging and checksums

```sh
python tools/make_release.py build-all --version 1.0.0 --platform win-x64 \
  --prefix-static install-static --prefix-shared install-shared --out dist
python tools/make_release.py verify --dist dist
```

`build-all` stages five deterministic archives (fixed timestamps, sorted
entries, text members normalized to UTF-8 without BOM and LF, per-file
`SHA256SUMS` inside each archive) and writes the outer `dist/SHA256SUMS`,
covering the six release classes. CMake probes the active linker with
`CheckLinkerFlag` and applies a timestamp-suppression flag only when it is
accepted (MinGW GCC `-Wl,--no-insert-timestamp`, MSVC `/Brepro`; Zig CC and
other linkers that reject it build without it). With GCC MinGW the shared
binary has no PE build timestamp, so rebuilding the same source with the same
toolchain reproduces the archives byte-for-byte:

| Class | File | Contents |
|---|---|---|
| source | `quirewise-pixel-<version>-src.zip` | tracked source snapshot (public headers, `src/`, tests, examples, tools, docs, CI, CMake, license) |
| static | `quirewise-pixel-<version>-<platform>-static.zip` | installed static prefix: header, `lib/libquirewise_pixel.a`, CMake package, docs, consumer example, license |
| shared | `quirewise-pixel-<version>-<platform>-shared.zip` | installed shared prefix: header, DLL/SO + import library, CMake package, docs, consumer example, license |
| headers | `quirewise-pixel-<version>-headers.zip` | `include/quirewise/pixel/pixel.h`, `VERSION`, `LICENSE`, dependency notes |
| cmake | `quirewise-pixel-<version>-cmake.zip` | `lib/cmake/QuirewisePixel/` (default static), `shared/lib/cmake/QuirewisePixel/` (shared variant), overlay instructions |
| checksums | `SHA256SUMS` | outer hashes of all archives |

`verify` checks the outer manifest, each archive's inner `SHA256SUMS` and
archive hygiene. Archives never contain scratch, cache or internal
directories. Individual archives can also be built with
`build --mode static|shared|source|headers|cmake`; `verify-bundle --archive
<zip>` verifies one archive. The source archive can be extracted into an empty
directory and built/tested with the normal CMake/CTest commands. This package
has no sibling dependencies, so no dependency licenses or archives are
bundled.

## Benchmark

`pixelbench` runs thirteen fixed 512x512-based microbenchmarks (conversion,
premultiply, unpack/pack, 2x area downscale, 4x bilinear upscale, 30-degree
rotation area/bilinear, shear area, composite, crop) and prints JSON with
`first_ms`, `median_ms`, `min_ms`, `max_ms`, `p95_ms` and a checksum per case.
Run it in three separate processes for a multi-process comparison; the tool
itself is single-process. Example:

```sh
./build/pixelbench --repeats 8 > run-1.json
./build/pixelbench --repeats 8 > run-2.json
./build/pixelbench --repeats 8 > run-3.json
```
