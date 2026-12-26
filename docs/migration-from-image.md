# Migration map: Image / PDF raster helpers -> quirewise-pixel

This document records which existing first-party pixel code informed
`quirewise-pixel` 1.0.0, what was generalised or deliberately left behind, and
what downstream repositories may replace on their own schedule. It is a
provenance and hand-off record, not a claim that old code has been deleted.

Sources inspected (read-only):

| Source | Baseline | Role |
|---|---|---|
| Quirewise Image repository | `2a3c34121142dd0a7f355fdda22af525e07bc408` (`src/v03/image/src/formats/image/`) | Old general pixel, scan and codec helpers |
| Quirewise PDF SDK repository | raster worktree commit `05001e2f74afeef3eaa2a2f961a213be51293e8e` (`raster/src/pdf_resample.c`, `raster/src/pdf_raster.c`) | Semantic reference for premultiplied filtering, area coverage and source-over rounding |
| Quirewise Image public pixel contract | `d72ed8b7d8643a9f2a360b2a64ae9ed625959ff2` (`include/quirewise/image/pixels.h`) | Shared 8-bit/storage/straight-alpha conventions |

All sources are Apache-2.0-licensed Quirewise first-party code (Copyright (c) 2026
Quirewise contributors). `quirewise-pixel` is a self-contained C11
reimplementation of the generic algorithms: it includes no Image or SDK source
file, no codec, no generated table and no external project code. No file is
copied from Image or the PDF SDK into this repository.

## Old function -> new public API

| Old location and function (baseline) | New capability in `quirewise-pixel` | What changed |
|---|---|---|
| `image_api.c`: `qwimage_decode` stride/size allocation and validation (`channels`, `size = stride*height`, dimension/format checks) | `qwpixel_image_is_valid`, `qwpixel_image_alloc`, `qwpixel_image_alloc_ex`, `qwpixel_image_release` | Validation and allocation generalised to all four formats, overflow-safe `stride*height`, 32768 side cap, budgets and cancellation; codecs stay in Image |
| `image_processing_api.c`: `gray_image_validate`, `gray_image_update_size`, `gray_image_pixel_count` | `qwpixel_image_is_valid`, `qwpixel_image_alloc_ex` | Gray-only document-scan helpers become generic raster validation; the deskew/perspective/dewarp algorithms themselves are **not** migrated |
| `scan_geometry.c`: `rotate_gray` (bilinear rotation of grayscale, white fill) | `qwpixel_sample_affine` with `QW_PIXEL_SAMPLE_BILINEAR`/`AREA` and edge modes | Generalised from gray-only/white-fill to GRAY8/RGB24/RGBA32/premultiplied, arbitrary affine matrices, `EDGE_CLAMP` or `EDGE_TRANSPARENT`, pixel-centre coordinates and premultiplied filtering. Scan detection heuristics are not migrated |
| `scan_advanced_geometry.c`: `sample_bilinear` (255 outside, gray) | Bilinear kernel inside `qwpixel_sample_affine` (`BILINEAR` mode and per-sub-sample kernel of `AREA`) | Same bilinear neighbour clamping inside the image; outside handling becomes `EDGE_TRANSPARENT` (no weight) or `EDGE_CLAMP`; formats generalised |
| `image_decode.c`: `webp_blend_pixel` (integer source-over for WebP animation canvas) | `qwpixel_composite` (core integer source-over) | Exact formulas preserved and generalised to any source/destination format pair, offsets/clipping, global opacity, premultiplied destinations and GRAY8 luma reduction; `webp_canvas_composite_frame` and codec frame logic stay with the codec/sequence layer |
| `image_decode.c`: `webp_canvas_composite_frame` | Not migrated (remains with WebP animation sequence) | Frame dispose/blend scheduling belongs to the animation/sequence layer, not to a generic pixel library |
| `webp_lossless.c`: `webpl_pack_components` | `qwpixel_pack`, `qwpixel_unpack` | Generalised from codec-internal component packing to 1/3/4 planar channels with arbitrary strides and zeroed padding |
| `png_decoder.c`: `png_decode_pixel`, `png_composite_white`, `png_read_sample`, `png_sample_to_byte` | Channel conversion/unpack concepts; explicit `qwpixel_composite` for flattening | PNG bit depths, palette, `tRNS`, Adam7 and CRC stay in the PNG codec. The old implicit "composite alpha to white" policy is not carried over: `quirewise-pixel` never flattens alpha implicitly; callers flatten explicitly over a chosen background |
| `bmp_decoder.c`, `icon_codec.c`, `pic_codec.c`, `qoi_codec.c`, `tga_codec.c`, `tiff_decode.c`: `*_composite_white` | Same policy: codec-specific composite stays in the codec; `qwpixel_composite` is available to callers | Codec legacy behaviour is untouched; new callers can composite over white/black/any background explicitly |
| `pdf_resample.c`: `add_sample`, `box_filter`, `qw_filter_image` | The AREA path of `qwpixel_sample_affine` | Kept: premultiplied weighting (`weight *= alpha`), exact box average for axis-aligned transforms, adaptive supersampling (`nx`, `ny`, boundary minimum 4), straight output normalised by accumulated alpha. Left in PDF: soft masks (same/different resolution), decode arrays, DeviceCMYK, bilevel, page compositing, coverage blend |
| `pdf_raster.c`: `qw_raster_channel` rounding | `qw_pixel_round_byte` (documented round-half-up `floor(v*255+0.5)`) | Same rounding rule for sampled bytes |
| `pdf_raster.c`: `qw_raster_blend` normal source-over; `qw_raster_blend_mode` | `qwpixel_composite` for source-over; blend modes remain in PDF | PDF blend modes (multiply, screen, overlay, etc.), clip masks, knockout, fill alpha and transparency-group backdrops stay in the PDF raster layer |
| `pdf_raster.c` nearest fast path | `QW_PIXEL_SAMPLE_NEAREST` | Same pixel-centre mapping; no PDF decode/mask handling |
| `pdf_scan.c` (path scan conversion, area coverage of vector paths) | Not migrated | Path coverage, curves and adaptive path flattening are PDF/vector semantics, not pixel resampling |

## Deliberately not migrated

- All image codecs and containers (PNG/APNG, WebP, GIF, JPEG, JP2, TIFF, EXR,
  PSD, DICOM, etc.). `quirewise-pixel` handles only raw 8-bit pixels.
- Fonts, glyph rasterisation, text layout, document models, PDF transparency
  groups, soft masks, path coverage, hinting or scan correction.
- The old Image scan module (`scan_geometry.c`, `scan_advanced_geometry.c`,
  `scan_tone.c`, `image_processing_api.c`) as a whole. Only the generic
  bilinear/rotation kernels were used as semantic input; the scan policy
  remains with the image/PDF scanning layer.
- The old Image "composite alpha to white" PNG/WebP/GIF behaviour.
  `quirewise-pixel` offers explicit compositing instead; codec alpha policy is
  owned by the codec and sequence layers.

## Replacement guidance for downstream Image and PDF integration

- **Image tree mapping / removal list**: there is no standalone generic pixel
  module in Image to remove. Candidates that duplicate `quirewise-pixel`
  functionality and may be replaced when their owners migrate are:
  `webp_lossless.c` component packing, `image_decode.c` canvas blending,
  `png_decoder.c` channel helpers (only if the PNG codec is refactored), and
  the generic rotation/bilinear helpers in
  `scan_geometry.c`/`scan_advanced_geometry.c` (only if the scan layer keeps
  using them). Until then they remain; `quirewise-pixel` does not require their
  removal. No Image file was modified by this repository.
- **PDF raster integration**: keep PDF masks, decode arrays, DeviceCMYK,
  bilevel, blend modes, clipping, transparency groups and page composition in
  the SDK. The generic filtering core can be routed through
  `qwpixel_sample_affine` AREA; the interior single-sample branch can use
  BILINEAR. Existing PDF raster tests and golden fixtures remain the PDF
  baseline; the offline comparison in this release (AREA vs `pdf_resample.c`:
  56/66 exact, max 1 code; BILINEAR vs pure bilinear: 56/66 exact, max 1 code)
  documents the expected agreement. The PDF raster layer owns SDK integration;
  `quirewise-pixel` never calls into the SDK.
- **Image sequences**: WebP/GIF/APNG frame compositing may call
  `qwpixel_composite` for source-over pixels once the sequence layer owns
  offsets and dispose/blend scheduling.
- **Performance work**: `tools/pixelbench.c` provides same-machine
  microbenchmarks; the measured numbers and method are recorded in the
  release notes for this version. PDF end-to-end numbers remain PDF
  performance data.

## Compatibility notes

- Formats and storage match the Image public pixel contract: 8-bit channels,
  row-major top-down, `stride >= width*channels`, `size == stride*height`,
  straight alpha. `quirewise-pixel` adds `RGBA32_PREMUL` and its own
  `QwPixelImage` type (the independent pixel declaration is maintained by this
  package; adapters map between `QwImagePixels` and `QwPixelImage`).
- `quirewise-pixel` is stricter about alpha loss than some old codec helpers:
  `qwpixel_convert` refuses partial-alpha reduction to GRAY8/RGB24 and
  `qwpixel_sample_affine` refuses alpha sources to non-alpha destinations.
  Callers that want a flattening fallback must choose a background explicitly
  with `qwpixel_composite`.
- Old scan rotation used pixel-corner coordinates with white fill;
  `quirewise-pixel` uses pixel-centre coordinates and explicit edge modes. A
  1:1 adaptation is not byte-identical at boundaries; use the alpha/edge rules
  when comparing pixels.
