# Operator capability matrix and extension list

Package: `quirewise-pixel` 1.0.0 (ABI 1). Status vocabulary:

- **已实现并实测** — implemented and exercised by the repository tests and/or
  installed-package consumer in this release.
- **已实现未实测** — implemented but not exercised in this environment.
- **不支持** — not provided; absent from the API or explicitly rejected.
- **占位** — placeholder; **none** in this package.

No function in this package is a placeholder or always-failing stub. Unsupported
subsets are either absent from the enumeration or rejected with a documented
negative `QwPixelStatus` before any output is written.

## 1. Storage, ownership and control

| Capability | Status | Contract / limits | Evidence |
|---|---|---|---|
| GRAY8 (1ch, 8-bit) | 已实现并实测 | row-major top-down, stride >= width | `pixel_test.c`: `test_layout`, `test_convert_*`, `test_pack_unpack` |
| RGB24 (3ch, 8-bit) | 已实现并实测 | R,G,B order, stride >= width*3 | same |
| RGBA32 (4ch, 8-bit, straight alpha) | 已实现并实测 | straight alpha; A=0 transparent, A=255 opaque | same, `composite_test.c`, `sample_test.c` |
| RGBA32_PREMUL (4ch, 8-bit, premultiplied) | 已实现并实测 | R',G',B' = round(C*A/255) <= A | `test_premultiply_error`, `test_premultiply_identity` |
| Arbitrary stride on input/output | 已实现并实测 | padding ignored on input; output padding zeroed | every suite; `fuzz_smoke.c` |
| Dimensions / overflow validation | 已实现并实测 | 1..32768 per side; `stride*height` overflow rejected | `test_layout`, `test_alloc`, fuzz invalid-argument loop |
| Allocation / ownership / release | 已实现并实测 | C heap; zero-initialised; NULL-safe/double-release-safe; failure resets output | `test_alloc`; `examples/consumer` |
| Resource budgets | 已实现并实测 | default 20M px / 80M bytes; explicit `max_pixels`/`max_bytes` | `test_alloc`, `test_budget_cancel_errors`, fuzz |
| Cancellation callbacks | 已实现并实测 | alloc before/after allocation; sampling & composite per destination row | `test_alloc`, `test_budget_cancel_errors`, `test_cancel`, fuzz |
| Determinism (same build/input) | 已实现并实测 | integer ops exact; double filters deterministic per build; checksums pinned | tests, `pixelbench` repeated runs |
| Thread safety of independent calls | 已实现未实测 | no global mutable state; independent calls on independent images may run concurrently; no concurrency test | code inspection; no thread test |

## 2. Pixel operators

| Operator | Status | Contract / limits | Evidence |
|---|---|---|---|
| `qwpixel_convert`: GRAY8 -> any | 已实现并实测 | grey replicated; alpha 255 for alpha targets | `test_convert_formats` |
| `qwpixel_convert`: RGB24 -> GRAY8 | 已实现并实测 | integer BT.601 luma `(77R+150G+29B+128)>>8`; lossy by design | `test_convert_luma` hand vectors |
| `qwpixel_convert`: RGB24 -> RGBA32 / RGBA32_PREMUL | 已实现并实测 | alpha 255; lossless | `test_convert_formats`; RGB->RGBA->RGB round trip |
| `qwpixel_convert`: RGBA32 -> RGBA32_PREMUL | 已实现并实测 | exact premultiply rule; `P<=A` | `test_convert_formats`, `test_premultiply_error` |
| `qwpixel_convert`: RGBA32_PREMUL -> RGBA32 | 已实现并实测 | exact unpremultiply rule; clamps `P>A` to 255 | `test_convert_formats`, `test_premultiply_error` |
| `qwpixel_convert`: same format | 已实现并实测 | byte-exact active copy; re-stride allowed | `test_convert_formats`, fuzz |
| `qwpixel_convert`: alpha -> GRAY8/RGB24 | 已实现并实测 | allowed only when every A==255 (lossless); else `UNSUPPORTED` before write | `test_convert_formats`, `test_convert_errors`, fuzz |
| `qwpixel_premultiply` / `qwpixel_unpremultiply` | 已实现并实测 | format-pair restricted; exact integer rounding; error bounds exhaustive | `test_premultiply_error`, `test_convert_formats` |
| `qwpixel_unpack` / `qwpixel_pack` | 已实现并实测 | 1/3/4 planes in channel order; arbitrary plane strides; zeroed padding; disjoint buffers enforced | `test_pack_unpack`, fuzz |
| `qwpixel_crop` | 已实现并实测 | strict in-bounds rectangle; same format; no partial crop; zeroed padding | `test_crop_stride`, fuzz |
| `qwpixel_composite` | 已实现并实测 | source-over only; any format pair; clipped offsets; opacity 1..255 (0=default 255); premultiplied destinations direct; integer rounding | `composite_test.c` (16 hand vectors, clipping, defaults, cancel), fuzz |
| `qwpixel_sample_affine`: nearest | 已实现并实测 | `floor` mapping; exact pixel conversion; clamp/transparent edges | `sample_test.c` identity, upscale, rotation, shear, translate |
| `qwpixel_sample_affine`: bilinear | 已实现并实测 | centre bilinear; edge-clamped neighbours; premultiplied filtering | `sample_test.c` hand table, alpha edge, W-pure comparison |
| `qwpixel_sample_affine`: area — axis-aligned | 已实现并实测 | exact box average over footprint; clamp/transparent edges | `sample_test.c` downscale; W-reference comparison |
| `qwpixel_sample_affine`: area — rotated/sheared | 已实现并实测 | adaptive bilinear supersampling (`nx`,`ny` 1..16; boundary >=4) | `sample_test.c` rotation/no-fringe/banding; W-reference comparison |
| Transparent-sample colour isolation | 已实现并实测 | filter in premultiplied space; transparent RGB never tints; identical output for transparent black vs transparent white backgrounds | `test_no_black_white_fringes`, `test_area_downscale` |
| Band consistency | 已实现并实测 | shifted-matrix band outputs byte-identical to full image rows/columns | `test_banding` |
| Cancellation/budget on sampling | 已实现并实测 | checked before write; row granularity | `test_budget_cancel_errors`, fuzz |
| Degenerate/huge finite matrices | 已实现并实测 | zero footprint -> zero output; very large finite matrices safe (clamp/skip; no OOB) | `test_budget_cancel_errors`, fuzz |
| NaN/Inf matrix rejection | 已实现并实测 | `INVALID_ARGUMENT` before write | `test_budget_cancel_errors` |

## 3. Unsupported in ABI 1 (explicitly out of scope)

| Feature | Status | Note |
|---|---|---|
| 1/2/4/10/12/16-bit samples, float32 | 不支持 | 8-bit channel formats only |
| BGR/BGRA/ARGB, YUV/planar/subsampled layouts | 不支持 | adapters convert to GRAY8/RGB24/RGBA32 first |
| ICC/colour management, linear-light gamma | 不支持 | no colour management; values used as-is |
| Porter-Duff operators other than source-over | 不支持 | copy/clear/destination-over/source-in/out/atop/xor absent |
| Separable blend modes (multiply, screen, overlay, ...) | 不支持 | PDF blend modes and knockout stay in PDF raster |
| Bicubic/Lanczos/mipmap filters | 不支持 | nearest/bilinear/area only |
| Wrap/mirror edge modes | 不支持 | clamp/transparent only |
| Dithering, SIMD, multithreaded dispatch | 不支持 | scalar C11; independent calls may run concurrently |
| In-place / overlapping source and destination | 不支持 | rejected with `INVALID_ARGUMENT` |
| Custom allocator hooks | 不支持 | C heap in ABI 1 |
| Image codecs, containers, file I/O | 不支持 | outside scope |
| PDF path coverage, hinting, transparency groups, soft masks | 不支持 | PDF-only semantics |
| Document scan correction (deskew/dewarp/perspective) | 不支持 | image/PDF scanning layer |
| Fonts, glyph rasterisation, document model | 不支持 | outside scope |

## 4. Extension list (retained beyond this release)

Kept for future releases and downstream planning; none is required by the
current acceptance requirements:

1. **Compositing (P1)**: additional Porter-Duff operators and separable blend
   modes as explicit operators; optional non-premultiplied filter switch for
   callers that need it; PDF-specific transparency-group/knockout logic stays
   in PDF.
2. **Resampling (P1)**: bicubic, Lanczos-2/3, mipmap/pyramid downsampling,
   separable prefilter for large reductions, optional `RESAMPLE_FAST`
   (nearest/bilinear) path for previews.
3. **Colour/precision (P1)**: linear-light sRGB option for filtering and
   compositing; 16-bit integer and float32 formats; 16-bit premultiplied storage.
4. **Formats/layout (P1)**: planar YUV 4:2:0/4:2:2/4:4:4, BGR/BGRA/ARGB orders,
   channel swizzle.
5. **Edges/regions (P2)**: WRAP/MIRROR edge modes; region-of-interest
   destination sub-rectangle; explicit tiled/banded API (current API already
   supports banding by matrix translation).
6. **Performance/embedding (P2)**: SIMD kernels (SSE2/AVX2/NEON) behind a
   build/runtime switch; custom allocator hooks; safe in-place operations;
   multithreaded row dispatch for very large images.
7. **Assurance (P2)**: sanitizer runs (ASan/UBSan/LSan) on Linux and macOS,
   32-bit builds, cross-platform byte-exactness tests for fractional paths,
   and long-running differential fuzzing against the PDF reference core.

## 5. Evidence summary

Local verification (Windows x64, GCC 15.2.0, CMake 3.29.2, Ninja 1.12.0, Zig CC
0.17.1):

- Static and shared CTest: 4/4 suites pass in each configuration.
- `quirewise_pixel_test`: 459,306 checks (includes exhaustive 65,536-pair
  premultiply enumeration).
- `quirewise_pixel_sample_test`: 1,081 checks (hand tables, rotation/shear,
  alpha edges/no fringes, banding, budgets/cancel/errors).
- `quirewise_pixel_composite_test`: 98 checks (16 hand vectors + clipping +
  defaults/cancel).
- `quirewise_pixel_fuzz_smoke`: 3,872 checks over random images/strides/
  matrices with guard canaries.
- Installed static and shared consumers: exit 0, identical printed hashes.
- DLL: exactly 21 exported `qwpixel_*` functions; imports only `KERNEL32.dll`
  and `msvcrt.dll`.

See `README.md` for the API contract summary and `docs/usage.md` for call
patterns.
